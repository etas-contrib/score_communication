/********************************************************************************
 * Copyright (c) 2026 Contributors to the Eclipse Foundation
 *
 * See the NOTICE file(s) distributed with this work for additional
 * information regarding copyright ownership.
 *
 * This program and the accompanying materials are made available under the
 * terms of the Apache License Version 2.0 which is available at
 * https://www.apache.org/licenses/LICENSE-2.0
 *
 * SPDX-License-Identifier: Apache-2.0
 ********************************************************************************/
#include "score/gateway_ipc_binding/impl/provider_service_binding.h"

#include "score/gateway_ipc_binding/error.h"
#include "score/gateway_ipc_binding/impl/sample_layout.h"
#include "score/mw/log/logging.h"

#include <score/utility.hpp>

#include <algorithm>
#include <string_view>
#include <utility>

namespace score::gateway_ipc_binding::mw_com
{
namespace
{

/// \brief Log prefix shared by the whole binding.
constexpr std::string_view kLogTag{"[gateway_ipc_binding]"};

void UnsetRegistrationChangedHandlers(const std::vector<score::mw::com::GenericSkeletonEvent*>& events) noexcept
{
    for (auto* const skeleton_event : events)
    {
        const auto unset = skeleton_event->UnsetReceiveHandlerRegistrationChangedHandler();
        if (!unset.has_value())
        {
            score::mw::log::LogWarn() << kLogTag
                                      << "Failed to unset the receive handler registration handler:" << unset.error();
        }
    }
}

bool SubscribeEventLogged(const score::socom::ClientConnector& connector, const score::socom::EventId event_id) noexcept
{
    const auto subscribed = connector.SubscribeEvent(event_id, score::socom::EventMode::kUpdate);
    if (!subscribed.has_value())
    {
        score::mw::log::LogWarn() << kLogTag << "Failed to subscribe to event" << event_id << ":" << subscribed.error();
        return false;
    }
    return true;
}

void UnsubscribeEventLogged(const score::socom::ClientConnector& connector,
                            const score::socom::EventId event_id) noexcept
{
    const auto unsubscribed = connector.UnsubscribeEvent(event_id);
    if (!unsubscribed.has_value())
    {
        score::mw::log::LogWarn() << kLogTag << "Failed to unsubscribe from event" << event_id << ":"
                                  << unsubscribed.error();
    }
}

}  // namespace

ProviderServiceBinding::ProviderServiceBinding(ConstructionToken, ServiceConfig config) noexcept
    : config_{std::move(config)}
{
    events_.reserve(config_.events.size());
    for (const auto& event : config_.events)
    {
        events_.push_back(Event{nullptr, event.max_payload_size, AddressedSampleSize(event)});
    }
}

ProviderServiceBinding::~ProviderServiceBinding() noexcept
{
    // Teardown order matters:
    // - LoLa terminates the process if a SampleAllocateePtr outlives its event.
    // - LoLa's UnsetReceiveHandlerRegistrationChangedHandler() is not synchronized against
    //   an offered skeleton's messaging callbacks, so StopOfferService() must run before
    //   unsetting receive-handler registration-changed handlers.

    // 1. Mark stopping and detach skeleton_event pointers under offer_mutex_ + mutex_, then
    //    release offer_mutex_ before draining in-flight SOCom reconcilers so a concurrent
    //    OnServiceStateChange() holding SOCom locks cannot deadlock on offer_mutex_.
    std::vector<score::mw::com::GenericSkeletonEvent*> events_to_unset{};
    {
        const std::lock_guard<std::mutex> offer_lock{offer_mutex_};
        const std::lock_guard<std::mutex> lock{mutex_};
        stopping_ = true;
        events_to_unset.reserve(events_.size());
        for (auto& event : events_)
        {
            if (event.skeleton_event != nullptr)
            {
                events_to_unset.push_back(event.skeleton_event);
                event.skeleton_event = nullptr;
            }
        }
    }

    score::socom::ClientConnector::Uptr connector{};
    {
        std::unique_lock<std::mutex> lock{mutex_};
        reconcile_cv_.wait(lock, [this]() noexcept {
            return std::none_of(events_.cbegin(), events_.cend(), [](const Event& event) noexcept {
                return event.reconciling;
            });
        });
        connector = std::move(client_connector_);
    }

    // 2. Destroy the SOCom connector outside all locks so running SOCom callbacks finish and any
    //    SampleAllocateePtr-backed payloads are released before StopOfferService().
    connector.reset();

    // 3. Snapshot offer state and extract the skeleton under offer_mutex_ + mutex_.
    bool was_offered{false};
    std::optional<score::mw::com::GenericSkeleton> skeleton_to_destroy{};
    {
        const std::lock_guard<std::mutex> offer_lock{offer_mutex_};
        const std::lock_guard<std::mutex> lock{mutex_};
        was_offered = service_available_;
        service_available_ = false;
        ++skeleton_epoch_;
        std::swap(skeleton_to_destroy, skeleton_);
    }

    // 4. Withdraw any active offer outside all locks before unsetting registration handlers.
    if (was_offered && skeleton_to_destroy.has_value())
    {
        skeleton_to_destroy->StopOfferService();
    }

    // 5. Unset registration-changed handlers outside all locks while skeleton_to_destroy is still
    //    alive, after StopOfferService() has unregistered LoLa messaging callbacks.
    UnsetRegistrationChangedHandlers(events_to_unset);

    // 6. Destroy the skeleton outside all locks.
    skeleton_to_destroy.reset();
}

Result<std::unique_ptr<ProviderServiceBinding>> ProviderServiceBinding::Create(score::socom::Runtime& runtime,
                                                                               const ServiceConfig& config) noexcept
{
    auto binding = std::make_unique<ProviderServiceBinding>(ConstructionToken{}, config);

    auto created = binding->CreateSkeleton();
    if (!created.has_value())
    {
        return MakeUnexpected<std::unique_ptr<ProviderServiceBinding>>(std::move(created).error());
    }

    auto connected = binding->CreateClientConnector(runtime, config);
    if (!connected.has_value())
    {
        return MakeUnexpected<std::unique_ptr<ProviderServiceBinding>>(std::move(connected).error());
    }

    return binding;
}

Result<void> ProviderServiceBinding::CreateSkeleton() noexcept
{
    auto specifier = MakeInstanceSpecifier(config_.instance_specifier);
    if (!specifier.has_value())
    {
        return MakeUnexpected<void>(std::move(specifier).error());
    }

    std::vector<score::mw::com::EventInfo> event_infos{};
    event_infos.reserve(config_.events.size());
    for (const auto& event : config_.events)
    {
        event_infos.push_back(score::mw::com::EventInfo{event.name, SampleMetaInfo(event)});
    }

    score::mw::com::GenericSkeletonServiceElementInfo element_info{};
    element_info.events = event_infos;

    auto skeleton = score::mw::com::GenericSkeleton::Create(specifier.value(), element_info);
    if (!skeleton.has_value())
    {
        score::mw::log::LogError() << kLogTag << "Failed to create the GenericSkeleton for"
                                   << config_.instance_specifier << ":" << skeleton.error();
        return MakeUnexpected(MwComBindingError::kRuntimeErrorServiceSetupFailed);
    }

    // Validate event presence, check laid-out sample sizes, and resolve event pointers in a single
    // GetEvents() pass; GenericSkeleton owns its event map on the heap so addresses stay stable
    // when moved into skeleton_.
    std::vector<score::mw::com::GenericSkeletonEvent*> resolved_events{};
    resolved_events.reserve(config_.events.size());
    {
        auto skeleton_events = skeleton->GetEvents();
        for (const auto& event : config_.events)
        {
            const auto entry = skeleton_events.find(event.name);
            if (entry == skeleton_events.cend())
            {
                score::mw::log::LogError() << kLogTag << "Event" << event.name << "of" << config_.instance_specifier
                                           << "is missing from the GenericSkeleton";
                return MakeUnexpected(MwComBindingError::kRuntimeErrorServiceSetupFailed);
            }
            const auto size_info = entry->second.GetSizeInfo();
            if (size_info.size != SampleSize(event))
            {
                score::mw::log::LogError()
                    << kLogTag << "Event" << event.name << "of" << config_.instance_specifier << "has sample size"
                    << size_info.size << "but" << SampleSize(event) << "was configured";
                return MakeUnexpected(MwComBindingError::kRuntimeErrorSampleSizeMismatch);
            }
            resolved_events.push_back(&entry->second);
        }
    }

    for (std::size_t index = 0U; index < resolved_events.size(); ++index)
    {
        const auto event_id = static_cast<score::socom::EventId>(index);
        const auto registered = resolved_events[index]->SetReceiveHandlerRegistrationChangedHandler(
            [this, event_id](const bool wanted) noexcept {
                OnPeerInterestChange(event_id, wanted);
            });
        if (!registered.has_value())
        {
            score::mw::log::LogError() << kLogTag << "Failed to register the receive handler registration handler:"
                                       << registered.error();
            for (std::size_t prev = 0U; prev < index; ++prev)
            {
                score::cpp::ignore = resolved_events[prev]->UnsetReceiveHandlerRegistrationChangedHandler();
            }
            return MakeUnexpected(MwComBindingError::kRuntimeErrorServiceSetupFailed);
        }
    }

    {
        const std::lock_guard<std::mutex> lock{mutex_};
        ++skeleton_epoch_;
        skeleton_retained_ = false;
        skeleton_.emplace(std::move(skeleton).value());
        for (std::size_t index = 0U; index < events_.size(); ++index)
        {
            events_[index].skeleton_event = resolved_events[index];
            events_[index].wanted_by_peer = false;
        }
    }
    return {};
}

Result<void> ProviderServiceBinding::CreateClientConnector(score::socom::Runtime& runtime,
                                                           const ServiceConfig& config) noexcept
{
    score::socom::ClientConnector::Callbacks callbacks{
        [this](const score::socom::ClientConnector&,
               const score::socom::ServiceState state,
               const score::socom::ServerServiceInterfaceDefinition&) {
            OnServiceStateChange(state);
        },
        [this](
            const score::socom::ClientConnector&, const score::socom::EventId event_id, score::socom::Payload payload) {
            OnEventUpdate(event_id, std::move(payload));
        },
        [](const score::socom::ClientConnector&, const score::socom::EventId event_id, score::socom::Payload) {
            // Requested updates have no LoLa counterpart: LoLa offers no pull API on the proxy side.
            score::mw::log::LogWarn() << kLogTag << "Dropping the requested update of event" << event_id
                                      << ": mw::com cannot transport requested event updates";
        },
        [this](const score::socom::ClientConnector&, const score::socom::EventId event_id) {
            return OnEventPayloadAllocate(event_id);
        }};

    auto connector = runtime.MakeClientConnector(
        score::socom::ServiceInterfaceDefinition{config.interface}, config.instance, std::move(callbacks));
    if (!connector.has_value())
    {
        score::mw::log::LogError() << kLogTag << "Failed to create the SOCom client connector for"
                                   << config.instance_specifier << ":" << connector.error();
        return MakeUnexpected(MwComBindingError::kRuntimeErrorServiceSetupFailed);
    }

    {
        const std::lock_guard<std::mutex> lock{mutex_};
        client_connector_ = std::move(connector).value();
    }
    // MakeClientConnector() already reports an available service through OnServiceStateChange(),
    // possibly before it returns. Those callbacks could not subscribe yet because the connector
    // did not exist, so catch up here outside all locks.
    for (std::size_t index = 0U; index < events_.size(); ++index)
    {
        ReconcileSubscription(static_cast<score::socom::EventId>(index));
    }
    return {};
}

void ProviderServiceBinding::OnServiceStateChange(const score::socom::ServiceState state) noexcept
{
    if (state == score::socom::ServiceState::kAvailable)
    {
        HandleServiceAvailable();
    }
    else
    {
        HandleServiceUnavailable();
    }
}

void ProviderServiceBinding::HandleServiceUnavailable() noexcept
{
    // Offering and withdrawing the offer must not run under mutex_; offer_mutex_ serializes the
    // two transitions against each other instead.
    const std::lock_guard<std::mutex> offer_lock{offer_mutex_};

    {
        const std::lock_guard<std::mutex> lock{mutex_};
        if (stopping_ || !service_available_)
        {
            return;
        }
        service_available_ = false;
        ++skeleton_epoch_;
        // SOCom drops all subscriptions when the service leaves the available state, so the flags
        // are cleared without calling SOCom back.
        for (auto& event : events_)
        {
            event.subscribed = false;
        }
    }

    if (!skeleton_.has_value())
    {
        return;
    }
    skeleton_->StopOfferService();

    std::vector<score::mw::com::GenericSkeletonEvent*> events_to_unset{};
    {
        const std::lock_guard<std::mutex> lock{mutex_};
        const bool no_peer_holds_a_subscription =
            std::none_of(events_.cbegin(), events_.cend(), [](const Event& event) noexcept {
                return event.wanted_by_peer;
            });
        if (!no_peer_holds_a_subscription)
        {
            // Keep the skeleton alive while any peer still holds a subscription so the
            // shared-memory subscription control block stays valid. Mark it retained so stale
            // wanted_by_peer flags are cleared before the next OfferService().
            skeleton_retained_ = true;
            return;
        }
        events_to_unset.reserve(events_.size());
        for (auto& event : events_)
        {
            if (event.skeleton_event != nullptr)
            {
                events_to_unset.push_back(event.skeleton_event);
                event.skeleton_event = nullptr;
            }
        }
    }

    UnsetRegistrationChangedHandlers(events_to_unset);

    // Move skeleton_ out under mutex_ so ~GenericSkeleton() runs outside mutex_ after every
    // in-flight operation under mutex_ has finished.
    std::optional<score::mw::com::GenericSkeleton> skeleton_to_destroy{};
    {
        const std::lock_guard<std::mutex> lock{mutex_};
        std::swap(skeleton_to_destroy, skeleton_);
    }
    skeleton_to_destroy.reset();
}

void ProviderServiceBinding::HandleServiceAvailable() noexcept
{
    bool became_available{false};
    {
        const std::lock_guard<std::mutex> offer_lock{offer_mutex_};

        bool has_skeleton{false};
        {
            const std::lock_guard<std::mutex> lock{mutex_};
            if (stopping_ || service_available_)
            {
                return;
            }
            has_skeleton = skeleton_.has_value();
            if (has_skeleton && skeleton_retained_)
            {
                // Clear stale peer-interest flags on a retained skeleton before re-offering;
                // LoLa's synchronous PrepareOffer() replays active peers via OnPeerInterestChange().
                for (auto& event : events_)
                {
                    event.wanted_by_peer = false;
                }
                skeleton_retained_ = false;
            }
        }

        if (!has_skeleton)
        {
            const auto recreated = CreateSkeleton();
            if (!recreated.has_value())
            {
                score::mw::log::LogError() << kLogTag << "Failed to recreate the GenericSkeleton:" << recreated.error();
                return;
            }
        }

        const auto offered = skeleton_->OfferService();
        if (!offered.has_value())
        {
            {
                const std::lock_guard<std::mutex> lock{mutex_};
                skeleton_retained_ = true;
            }
            score::mw::log::LogError() << kLogTag << "Failed to offer the bridged service:" << offered.error();
            return;
        }

        // Commit availability only after skeleton setup and OfferService() both succeeded.
        const std::lock_guard<std::mutex> lock{mutex_};
        if (!stopping_)
        {
            service_available_ = true;
            became_available = true;
        }
    }

    // Reconcile outside both offer_mutex_ and mutex_ so SOCom calls never run under binding locks.
    if (became_available)
    {
        for (std::size_t index = 0U; index < events_.size(); ++index)
        {
            ReconcileSubscription(static_cast<score::socom::EventId>(index));
        }
    }
}

void ProviderServiceBinding::OnPeerInterestChange(const score::socom::EventId event_id, const bool wanted) noexcept
{
    {
        const std::lock_guard<std::mutex> lock{mutex_};
        if (stopping_ || (event_id >= events_.size()))
        {
            return;
        }
        auto& event = events_[event_id];
        event.wanted_by_peer = wanted;
        const bool desired = service_available_ && event.wanted_by_peer;
        if (desired == event.subscribed)
        {
            return;
        }
    }
    ReconcileSubscription(event_id);
}

void ProviderServiceBinding::ReconcileSubscription(const score::socom::EventId event_id) noexcept
{
    std::unique_lock<std::mutex> lock{mutex_};
    if (stopping_ || (client_connector_ == nullptr) || (event_id >= events_.size()))
    {
        // Either shutting down or still inside CreateClientConnector(), which reconciles once done.
        return;
    }

    auto& event = events_[event_id];
    const auto is_desired = [this, &event]() noexcept {
        return service_available_ && event.wanted_by_peer;
    };
    if (event.reconciling || (is_desired() == event.subscribed))
    {
        return;
    }

    event.reconciling = true;
    auto* const connector = client_connector_.get();
    while (!stopping_)
    {
        const bool desired = is_desired();
        if (desired == event.subscribed)
        {
            break;
        }

        if (desired)
        {
            const auto observed_epoch = skeleton_epoch_;
            lock.unlock();
            const bool subscribed = SubscribeEventLogged(*connector, event_id);
            lock.lock();
            if (stopping_)
            {
                break;
            }
            if (skeleton_epoch_ != observed_epoch)
            {
                // Service availability cycled while SubscribeEvent() ran, so the call targeted an
                // outdated offer epoch; leave event.subscribed false and re-evaluate against the
                // current epoch.
                continue;
            }
            if (!subscribed)
            {
                break;
            }
            event.subscribed = true;
        }
        else
        {
            event.subscribed = false;
            lock.unlock();
            UnsubscribeEventLogged(*connector, event_id);
            lock.lock();
        }
    }
    event.reconciling = false;
    reconcile_cv_.notify_all();
}

Result<score::socom::WritablePayload> ProviderServiceBinding::OnEventPayloadAllocate(
    const score::socom::EventId event_id) noexcept
{
    const std::lock_guard<std::mutex> lock{mutex_};

    if (event_id >= events_.size())
    {
        return MakeUnexpected(MwComBindingError::kLogicErrorUnknownEvent);
    }
    auto& event = events_[event_id];
    if (!service_available_ || (event.skeleton_event == nullptr))
    {
        return MakeUnexpected(MwComBindingError::kRuntimeErrorSampleAllocationFailed);
    }

    auto sample = event.skeleton_event->Allocate();
    if (!sample.has_value())
    {
        // Back pressure: every slot is held by the peer or still in flight.
        score::mw::log::LogWarn() << kLogTag << "Failed to allocate a sample for event" << event_id << ":"
                                  << sample.error();
        return MakeUnexpected(MwComBindingError::kRuntimeErrorSampleAllocationFailed);
    }

    auto* const sample_base = static_cast<std::byte*>(sample.value().Get());
    if (sample_base == nullptr)
    {
        score::mw::log::LogError() << kLogTag << "Allocated a null sample pointer for event" << event_id;
        return MakeUnexpected(MwComBindingError::kRuntimeErrorSampleAllocationFailed);
    }

    return score::socom::WritablePayload{
        score::socom::WritablePayload::WritableSpan{sample_base, event.addressed_sample_size}.subspan(
            kSamplePrefixSize),
        AllocatedSample{this, skeleton_epoch_, event_id, std::move(sample).value()}};
}

void ProviderServiceBinding::OnEventUpdate(const score::socom::EventId event_id, score::socom::Payload payload) noexcept
{
    const std::lock_guard<std::mutex> lock{mutex_};
    // Move into a local scoped inside mutex_ so any dropped SampleAllocateePtr is destroyed
    // before mutex_ releases, preventing a race against StopOfferService() / ~GenericSkeleton().
    auto consumed_payload = std::move(payload);

    if (event_id >= events_.size())
    {
        return;
    }

    const auto& event = events_[event_id];
    if (!service_available_ || (event.skeleton_event == nullptr))
    {
        return;
    }

    auto* const allocated = consumed_payload.GetUserData<AllocatedSample>();
    if ((allocated == nullptr) || (allocated->owner != this) || (allocated->skeleton_epoch != skeleton_epoch_) ||
        (allocated->event_id != event_id) || (allocated->sample.Get() == nullptr))
    {
        score::mw::log::LogWarn() << kLogTag << "Dropping the update of event" << event_id
                                  << ": the payload is not backed by a matching mw::com sample";
        return;
    }

    const auto length = consumed_payload.Data().size();
    if ((length > event.max_payload_size) || (length > kMaxPayloadLength))
    {
        score::mw::log::LogError() << kLogTag << "Dropping the update of event" << event_id << ": payload length"
                                   << length << "exceeds maximum" << event.max_payload_size;
        return;
    }

    WritePayloadLength(static_cast<std::byte*>(allocated->sample.Get()), length);

    const auto sent = event.skeleton_event->Send(std::move(allocated->sample));
    if (!sent.has_value())
    {
        score::mw::log::LogWarn() << kLogTag << "Failed to send event" << event_id << ":" << sent.error();
    }
}

}  // namespace score::gateway_ipc_binding::mw_com
