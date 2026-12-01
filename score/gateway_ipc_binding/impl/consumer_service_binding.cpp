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
#include "score/gateway_ipc_binding/impl/consumer_service_binding.h"

#include "score/gateway_ipc_binding/error.h"
#include "score/gateway_ipc_binding/impl/sample_layout.h"
#include "score/mw/log/logging.h"
#include "score/socom/payload.h"

#include <score/assert.hpp>
#include <score/utility.hpp>

#include <algorithm>
#include <condition_variable>
#include <cstddef>
#include <memory>
#include <mutex>
#include <string_view>
#include <utility>
#include <vector>

namespace score::gateway_ipc_binding::mw_com
{
namespace
{

/// \brief Log prefix shared by the whole binding.
constexpr std::string_view kLogTag{"[gateway_ipc_binding]"};

/// \brief Nesting depth of active `OnSamplesAvailable()` calls on the current thread across all
///        `ConsumerServiceBinding` instances, matching LoLa's process-wide receive-handler flag.
thread_local std::size_t g_receive_handler_depth{0U};

/// \brief RAII scope guard that increments and decrements `g_receive_handler_depth`.
class ReceiveHandlerDepthGuard final
{
  public:
    ReceiveHandlerDepthGuard() noexcept
    {
        ++g_receive_handler_depth;
    }

    ~ReceiveHandlerDepthGuard() noexcept
    {
        --g_receive_handler_depth;
    }

    ReceiveHandlerDepthGuard(const ReceiveHandlerDepthGuard&) = delete;
    ReceiveHandlerDepthGuard& operator=(const ReceiveHandlerDepthGuard&) = delete;
    ReceiveHandlerDepthGuard(ReceiveHandlerDepthGuard&&) = delete;
    ReceiveHandlerDepthGuard& operator=(ReceiveHandlerDepthGuard&&) = delete;
};

}  // namespace

ConsumerServiceBinding::ConsumerServiceBinding(ConstructionToken,
                                               const std::vector<EventConfig>& events,
                                               const std::size_t max_sample_count,
                                               std::string instance_specifier,
                                               score::mw::com::InstanceSpecifier specifier,
                                               score::concurrency::Executor& reconcile_executor) noexcept
    : instance_specifier_{std::move(instance_specifier)},
      specifier_{std::move(specifier)},
      reconcile_executor_{reconcile_executor}
{
    for (const auto& event : events)
    {
        events_.emplace_back(event.name, event.max_payload_size, max_sample_count);
    }
}

ConsumerServiceBinding::~ConsumerServiceBinding() noexcept
{
    // Stop discovery first so no find handler can race with the teardown below.
    std::optional<score::mw::com::FindServiceHandle> find_handle{};
    {
        const std::lock_guard<std::mutex> lock{mutex_};
        stopping_ = true;
        ++discovery_epoch_;
        std::swap(find_handle, find_handle_);
    }
    if (find_handle.has_value())
    {
        const auto stopped = score::mw::com::GenericProxy::StopFindService(find_handle.value());
        if (!stopped.has_value())
        {
            score::mw::log::LogError() << kLogTag << "Failed to stop service discovery for" << instance_specifier_
                                       << ":" << stopped.error();
        }
    }

    DetachFromPeer();

    // After DetachFromPeer() returns, no receive handler or SOCom callback can fire again, so no
    // new deferred reconcile tasks can be posted. Drain any tasks already queued on the shared
    // reconcile executor before destroying this binding.
    {
        std::unique_lock<std::mutex> lock{mutex_};
        reconcile_cv_.wait(lock, [this]() noexcept {
            return pending_reconcile_tasks_ == 0U;
        });
    }

    // The disabled connector never calls back, so it can be dropped last.
    disabled_connector_.reset();
}

Result<std::unique_ptr<ConsumerServiceBinding>> ConsumerServiceBinding::Create(
    score::socom::Runtime& runtime,
    const ServiceConfig& config,
    score::concurrency::Executor& reconcile_executor) noexcept
{
    auto specifier = MakeInstanceSpecifier(config.instance_specifier);
    if (!specifier.has_value())
    {
        return MakeUnexpected<std::unique_ptr<ConsumerServiceBinding>>(std::move(specifier).error());
    }

    auto deployed = CheckInstanceIsDeployed(specifier.value(), config.instance_specifier);
    if (!deployed.has_value())
    {
        return MakeUnexpected<std::unique_ptr<ConsumerServiceBinding>>(std::move(deployed).error());
    }

    auto binding = std::make_unique<ConsumerServiceBinding>(ConstructionToken{},
                                                            config.events,
                                                            config.max_sample_count,
                                                            config.instance_specifier,
                                                            std::move(specifier).value(),
                                                            reconcile_executor);

    auto created = binding->CreateServerConnector(runtime, config);
    if (!created.has_value())
    {
        return MakeUnexpected<std::unique_ptr<ConsumerServiceBinding>>(std::move(created).error());
    }

    return binding;
}

Result<void> ConsumerServiceBinding::CreateServerConnector(score::socom::Runtime& runtime,
                                                           const ServiceConfig& config) noexcept
{
    score::socom::DisabledServerConnector::Callbacks callbacks{
        [](score::socom::EnabledServerConnector&,
           score::socom::MethodId,
           score::socom::Payload,
           score::socom::MethodCallReplyDataOpt) -> score::socom::MethodInvocation::Uptr {
            // GenericProxy and GenericSkeleton are event-only, so bridged methods are not supported.
            return nullptr;
        },
        [this](score::socom::EnabledServerConnector&,
               const score::socom::EventId event_id,
               const score::socom::EventState state) {
            OnEventSubscriptionChange(event_id, state == score::socom::EventState::kSubscribed);
        },
        [](score::socom::EnabledServerConnector&, const score::socom::EventId event_id) {
            // LoLa has no pull API on the proxy side.
            score::mw::log::LogWarn() << kLogTag << "Ignoring the update request for event" << event_id
                                      << ": mw::com cannot serve requested event updates";
        },
        [](score::socom::EnabledServerConnector&, score::socom::MethodId) -> Result<score::socom::WritablePayload> {
            return score::socom::WritablePayload{score::socom::WritablePayload::WritableSpan{}};
        }};

    const score::socom::ServerServiceInterfaceDefinition definition{
        config.interface, score::socom::ToNumOfMethods(0U), score::socom::ToNumOfEvents(config.events.size())};

    auto connector = runtime.MakeServerConnector(definition, config.instance, std::move(callbacks));
    if (!connector.has_value())
    {
        score::mw::log::LogError() << kLogTag << "Failed to create the SOCom server connector for"
                                   << config.instance_specifier << ":" << connector.error();
        return MakeUnexpected(MwComBindingError::kRuntimeErrorServiceSetupFailed);
    }

    disabled_connector_ = std::move(connector).value();
    return {};
}

Result<void> ConsumerServiceBinding::Start() noexcept
{
    {
        const std::lock_guard<std::mutex> lock{mutex_};
        if (started_)
        {
            return MakeUnexpected(MwComBindingError::kLogicErrorAlreadyStarted);
        }
        started_ = true;
    }

    // The handler can already be invoked from within StartFindService on this very thread. Every
    // member it touches is initialized at this point, and no binding mutex is held across the
    // call so discovery lock order is preserved.
    auto find_handle = score::mw::com::GenericProxy::StartFindService(
        [this](auto handles, auto) noexcept {
            OnFindService(std::move(handles));
        },
        specifier_);
    if (!find_handle.has_value())
    {
        {
            const std::lock_guard<std::mutex> lock{mutex_};
            started_ = false;
        }
        score::mw::log::LogError() << kLogTag << "Failed to start service discovery for" << instance_specifier_ << ":"
                                   << find_handle.error();
        return MakeUnexpected(MwComBindingError::kRuntimeErrorServiceFindFailed);
    }

    const std::lock_guard<std::mutex> lock{mutex_};
    find_handle_ = std::move(find_handle).value();
    return {};
}

void ConsumerServiceBinding::OnFindService(
    score::mw::com::ServiceHandleContainer<score::mw::com::HandleType> handles) noexcept
{
    if (handles.empty())
    {
        score::mw::log::LogInfo() << kLogTag << "Bridged service" << instance_specifier_ << "is gone";
        DetachFromPeer();
        return;
    }

    // maxSubscribers is 1 per instance, so there is at most one active peer daemon; use
    // handles.front() consistently across duplicate-handle and replacement checks.
    const auto& target_handle = handles.front();
    std::optional<score::mw::com::GenericProxy> outdated_proxy{};
    std::uint64_t expected_epoch{0U};
    {
        const std::lock_guard<std::mutex> lifecycle_lock{lifecycle_mutex_};
        bool need_detach{false};
        {
            const std::lock_guard<std::mutex> lock{mutex_};
            if (stopping_)
            {
                return;
            }
            if (active_handle_.has_value() && (*active_handle_ == target_handle))
            {
                return;
            }
            need_detach = proxy_.has_value() || (enabled_connector_ != nullptr);
            expected_epoch = ++discovery_epoch_;
        }
        if (need_detach)
        {
            outdated_proxy = DetachFromPeerLocked();
        }
    }
    // Destroy any replaced proxy outside all binding locks.
    outdated_proxy.reset();

    AttachToPeer(target_handle, expected_epoch);
}

void ConsumerServiceBinding::AttachToPeer(score::mw::com::HandleType handle,
                                          const std::uint64_t expected_epoch) noexcept
{
    const auto peer_handle = handle;
    // Outside the locks on purpose: Create() starts the proxy's auto-reconnect discovery and
    // therefore takes the mw::com discovery lock, see the lock-order note in the header.
    auto created = score::mw::com::GenericProxy::Create(std::move(handle));
    if (!created.has_value())
    {
        score::mw::log::LogError() << kLogTag << "Failed to create the GenericProxy for" << instance_specifier_ << ":"
                                   << created.error();
        return;
    }

    // Validate and resolve event pointers before taking any binding lock; GenericProxy owns its
    // event map on the heap so event addresses remain stable when created.value() moves into proxy_.
    const auto resolved_events = ResolveProxyEvents(created.value());
    if (!resolved_events.has_value())
    {
        return;
    }

    // A proxy superseded while locks were released is carried out of the locked region here
    // because destroying it takes the mw::com discovery lock as well.
    std::optional<score::mw::com::GenericProxy> rejected{};
    bool enabled{false};
    {
        const std::lock_guard<std::mutex> lifecycle_lock{lifecycle_mutex_};

        score::socom::DisabledServerConnector::Uptr disabled{};
        {
            const std::lock_guard<std::mutex> lock{mutex_};

            if (stopping_ || (discovery_epoch_ != expected_epoch) || proxy_.has_value() ||
                (disabled_connector_ == nullptr))
            {
                rejected.emplace(std::move(created).value());
            }
            else
            {
                proxy_.emplace(std::move(created).value());
                for (std::size_t index = 0U; index < events_.size(); ++index)
                {
                    events_[index].proxy_event = (*resolved_events)[index].first;
                    events_[index].max_payload_size = (*resolved_events)[index].second;
                }
                active_handle_.emplace(peer_handle);
                disabled = std::move(disabled_connector_);
            }
        }

        if (disabled != nullptr)
        {
            // Only under lifecycle_mutex_: Enable() makes local applications connect and
            // subscribe, so it takes SOCom locks that SOCom also holds while invoking
            // OnEventSubscriptionChange(). Callbacks firing inside Enable() only record
            // wanted_locally under mutex_ because enabled_connector_ is still null, and the
            // reconcile loop below acts on that state once enabled_connector_ is stored.
            auto enabled_connector = score::socom::DisabledServerConnector::Enable(std::move(disabled));

            {
                const std::lock_guard<std::mutex> lock{mutex_};
                enabled_connector_ = std::move(enabled_connector);
            }
            for (std::size_t index = 0U; index < events_.size(); ++index)
            {
                ReconcileSubscription(static_cast<score::socom::EventId>(index));
            }
            enabled = true;
        }
    }

    // Not under any binding lock, see DetachFromPeer().
    rejected.reset();

    if (enabled)
    {
        score::mw::log::LogInfo() << kLogTag << "Bridged service" << instance_specifier_ << "is available";
    }
}

std::optional<std::vector<std::pair<score::mw::com::GenericProxyEvent*, std::size_t>>>
ConsumerServiceBinding::ResolveProxyEvents(const score::mw::com::GenericProxy& proxy) const noexcept
{
    // Not const: the const find() overload would only hand out a const event.
    auto proxy_events = proxy.GetEvents();
    std::vector<std::pair<score::mw::com::GenericProxyEvent*, std::size_t>> resolved{};
    resolved.reserve(events_.size());
    for (const auto& event : events_)
    {
        const auto entry = proxy_events.find(event.name);
        if (entry == proxy_events.cend())
        {
            score::mw::log::LogError() << kLogTag << "Event" << event.name << "of" << instance_specifier_
                                       << "is missing from the GenericProxy, the service stays unavailable";
            return std::nullopt;
        }

        // Check that the provider's sample size covers our configured minimum (0 in someipd)
        // without unsigned addition overflow, then adopt the provider's actual max payload size.
        const auto peer_sample_size = entry->second.GetDataTypeSizeInfo().Size();
        if ((peer_sample_size < kSamplePrefixSize) ||
            ((peer_sample_size - kSamplePrefixSize) < event.configured_max_payload_size))
        {
            const auto expected =
                AddressedSampleSize(EventConfig{event.name, MwComEventId{0U}, event.configured_max_payload_size});
            score::mw::log::LogError() << kLogTag << "Event" << event.name << "of" << instance_specifier_
                                       << "has peer sample size" << peer_sample_size << "but at least" << expected
                                       << "was configured, the service stays unavailable";
            return std::nullopt;
        }

        resolved.emplace_back(&entry->second, peer_sample_size - kSamplePrefixSize);
    }
    return resolved;
}

bool ConsumerServiceBinding::IsSubscriptionDesired(const Event& event) const noexcept
{
    return event.wanted_locally && (event.proxy_event != nullptr) && (enabled_connector_ != nullptr);
}

bool ConsumerServiceBinding::CanReceiveSamples(const Event& event) const noexcept
{
    return event.subscribed && IsSubscriptionDesired(event);
}

void ConsumerServiceBinding::DetachFromPeer() noexcept
{
    std::optional<score::mw::com::GenericProxy> proxy{};
    {
        const std::lock_guard<std::mutex> lifecycle_lock{lifecycle_mutex_};
        {
            const std::lock_guard<std::mutex> lock{mutex_};
            ++discovery_epoch_;
        }
        proxy = DetachFromPeerLocked();
    }

    // Not under any binding lock, see the lock-order note in the header. Nothing else can reach
    // this proxy any more: it was swapped out and every event pointer into it was cleared under
    // mutex_, so dropping it late is safe.
    proxy.reset();
}

std::optional<score::mw::com::GenericProxy> ConsumerServiceBinding::DetachFromPeerLocked() noexcept
{
    std::optional<score::mw::com::GenericProxy> proxy{};

    std::vector<score::mw::com::GenericProxyEvent*> subscribed{};
    subscribed.reserve(events_.size());
    {
        std::unique_lock<std::mutex> lock{mutex_};
        detaching_ = true;
        reconcile_cv_.wait(lock, [this]() noexcept {
            return std::none_of(events_.cbegin(), events_.cend(), [](const Event& event) noexcept {
                return event.reconciling;
            });
        });
        for (auto& event : events_)
        {
            if (event.subscribed && (event.proxy_event != nullptr))
            {
                subscribed.push_back(event.proxy_event);
            }
            event.subscribed = false;
        }
    }

    // Stop receive handlers before disabling the connector: UnsetReceiveHandler() blocks until
    // all running OnSamplesAvailable() calls (including UpdateEvent()) have returned, while
    // enabled_connector_ is still alive and no SOCom lock is held yet.
    for (auto* const proxy_event : subscribed)
    {
        score::cpp::ignore = proxy_event->UnsetReceiveHandler();
    }

    score::socom::EnabledServerConnector::Uptr enabled{};
    {
        const std::lock_guard<std::mutex> lock{mutex_};
        enabled = std::move(enabled_connector_);
    }
    if (enabled != nullptr)
    {
        auto disabled = score::socom::EnabledServerConnector::Disable(std::move(enabled));
        const std::lock_guard<std::mutex> lock{mutex_};
        disabled_connector_ = std::move(disabled);
    }

    // Unsubscribe only after Disable() has disconnected local SOCom clients and released any
    // SamplePtr-backed payloads; LoLa aborts if a subscription outlives its event or is dropped
    // while SamplePtrs are still held.
    for (auto* const proxy_event : subscribed)
    {
        proxy_event->Unsubscribe();
    }

    {
        const std::lock_guard<std::mutex> lock{mutex_};
        std::swap(proxy, proxy_);
        active_handle_.reset();
        for (auto& event : events_)
        {
            event.proxy_event = nullptr;
            event.wanted_locally = false;
        }
        detaching_ = false;
    }

    return proxy;
}

void ConsumerServiceBinding::OnEventSubscriptionChange(const score::socom::EventId event_id,
                                                       const bool subscribed) noexcept
{
    bool defer_to_executor{false};
    {
        const std::lock_guard<std::mutex> lock{mutex_};
        if (stopping_ || (event_id >= events_.size()))
        {
            return;
        }
        auto& event = events_[event_id];
        event.wanted_locally = subscribed;
        if (IsSubscriptionDesired(event) == event.subscribed)
        {
            return;
        }
        // LoLa holds its per-event handler lock and thread-local handler context across the entire
        // receive callback, so any subscription change triggered synchronously inside UpdateEvent()
        // must reconcile on a separate worker thread.
        if (g_receive_handler_depth > 0U)
        {
            ++pending_reconcile_tasks_;
            defer_to_executor = true;
        }
    }

    if (defer_to_executor)
    {
        class PendingTaskGuard final
        {
          public:
            explicit PendingTaskGuard(ConsumerServiceBinding& owner) noexcept : owner_{&owner} {}
            PendingTaskGuard(const PendingTaskGuard&) = delete;
            PendingTaskGuard& operator=(const PendingTaskGuard&) = delete;
            PendingTaskGuard(PendingTaskGuard&& other) noexcept : owner_{std::exchange(other.owner_, nullptr)} {}
            PendingTaskGuard& operator=(PendingTaskGuard&&) = delete;
            ~PendingTaskGuard() noexcept
            {
                if (owner_ != nullptr)
                {
                    owner_->OnPendingReconcileTaskFinished();
                }
            }

          private:
            ConsumerServiceBinding* owner_{nullptr};
        };

        reconcile_executor_.Post(
            [this, event_id, guard = PendingTaskGuard{*this}](const score::cpp::stop_token& token) noexcept {
                if (!token.stop_requested())
                {
                    ReconcileSubscription(event_id);
                }
                score::cpp::ignore = guard;
            });
        return;
    }

    ReconcileSubscription(event_id);
}

void ConsumerServiceBinding::OnPendingReconcileTaskFinished() noexcept
{
    const std::lock_guard<std::mutex> lock{mutex_};
    SCORE_LANGUAGE_FUTURECPP_ASSERT(pending_reconcile_tasks_ > 0U);
    --pending_reconcile_tasks_;
    if (pending_reconcile_tasks_ == 0U)
    {
        reconcile_cv_.notify_all();
    }
}

bool ConsumerServiceBinding::TrySubscribeLocked(const score::socom::EventId event_id,
                                                Event& event,
                                                std::unique_lock<std::mutex>& lock) noexcept
{
    auto* const proxy_event = event.proxy_event;
    const auto max_sample_count = event.max_sample_count;
    lock.unlock();

    const auto result = proxy_event->Subscribe(max_sample_count);
    if (!result.has_value())
    {
        score::mw::log::LogError() << kLogTag << "Failed to subscribe to event" << event.name << "of"
                                   << instance_specifier_ << ":" << result.error();
        lock.lock();
        return false;
    }

    lock.lock();
    if (stopping_ || detaching_ || !IsSubscriptionDesired(event))
    {
        lock.unlock();
        proxy_event->Unsubscribe();
        lock.lock();
        return true;
    }
    event.subscribed = true;
    lock.unlock();

    const auto handler_set = proxy_event->SetReceiveHandler([this, event_id]() noexcept {
        OnSamplesAvailable(event_id);
    });
    if (!handler_set.has_value())
    {
        score::mw::log::LogError() << kLogTag << "Failed to set the receive handler for event" << event.name << "of"
                                   << instance_specifier_ << ":" << handler_set.error();
        lock.lock();
        event.subscribed = false;
        lock.unlock();
        proxy_event->Unsubscribe();
        lock.lock();
        return false;
    }

    lock.lock();
    return true;
}

void ConsumerServiceBinding::ReconcileSubscription(const score::socom::EventId event_id) noexcept
{
    std::unique_lock<std::mutex> lock{mutex_};
    auto& event = events_[event_id];
    if (stopping_ || detaching_ || event.reconciling || (IsSubscriptionDesired(event) == event.subscribed))
    {
        return;
    }

    event.reconciling = true;
    while (!stopping_ && !detaching_)
    {
        const auto desired = IsSubscriptionDesired(event);
        if (desired == event.subscribed)
        {
            break;
        }

        if (desired)
        {
            if (!TrySubscribeLocked(event_id, event, lock))
            {
                break;
            }
        }
        else
        {
            auto* const proxy_event = event.proxy_event;
            event.subscribed = false;
            lock.unlock();
            score::cpp::ignore = proxy_event->UnsetReceiveHandler();
            proxy_event->Unsubscribe();
            lock.lock();
        }
    }
    event.reconciling = false;
    reconcile_cv_.notify_all();
}

void ConsumerServiceBinding::OnSamplesAvailable(const score::socom::EventId event_id) noexcept
{
    Event* event_ptr{nullptr};
    {
        const std::lock_guard<std::mutex> lock{mutex_};
        if ((event_id >= events_.size()) || !CanReceiveSamples(events_[event_id]))
        {
            return;
        }
        event_ptr = &events_[event_id];
    }

    auto& event = *event_ptr;
    const std::lock_guard<std::mutex> rx_lock{event.rx_mutex};

    score::mw::com::GenericProxyEvent* proxy_event{nullptr};
    std::size_t max_sample_count{0U};
    {
        const std::lock_guard<std::mutex> lock{mutex_};
        if (!CanReceiveSamples(event))
        {
            return;
        }
        proxy_event = event.proxy_event;
        max_sample_count = event.max_sample_count;
    }

    const ReceiveHandlerDepthGuard depth_guard{};

    // Step 1: drain all available samples from LoLa into the pre-reserved batch so
    // GetNewSamples() returns and ~TrackerGuardFactory() releases unused slot guards before any
    // SOCom callback can fire.
    event.sample_batch.clear();
    const auto received = proxy_event->GetNewSamples(
        [&batch = event.sample_batch](score::mw::com::SamplePtr<void> sample) noexcept {
            if (sample.get() != nullptr)
            {
                batch.emplace_back(std::move(sample));
            }
        },
        max_sample_count);
    if (!received.has_value())
    {
        score::mw::log::LogWarn() << kLogTag << "Failed to get new samples of event" << event.name << "of"
                                  << instance_specifier_ << ":" << received.error();
    }

    // Step 2: forward drained samples via UpdateEvent() with mutex_ unlocked.
    for (auto& slot : event.sample_batch)
    {
        auto sample = std::move(slot);
        const auto* const sample_base = static_cast<const std::byte*>(sample.get());
        const auto length = ReadPayloadLength(sample_base);

        score::socom::EnabledServerConnector* target_connector{nullptr};
        std::size_t max_payload_size{0U};
        {
            const std::lock_guard<std::mutex> lock{mutex_};
            if (!CanReceiveSamples(event))
            {
                break;
            }
            max_payload_size = event.max_payload_size;
            target_connector = enabled_connector_.get();
        }

        if (length > max_payload_size)
        {
            score::mw::log::LogError() << kLogTag << "Dropping a sample of event" << event.name << "of"
                                       << instance_specifier_ << ": payload length" << length
                                       << "exceeds the peer's maximum of" << max_payload_size;
            continue;
        }

        score::socom::Payload payload{
            score::socom::Payload::Span{sample_base, kSamplePrefixSize + length}.subspan(kSamplePrefixSize),
            std::move(sample)};

        const auto updated = target_connector->UpdateEvent(event_id, std::move(payload));
        if (!updated.has_value())
        {
            score::mw::log::LogWarn() << kLogTag << "Failed to forward event" << event.name << "of"
                                      << instance_specifier_ << ":" << updated.error();
        }
    }
    event.sample_batch.clear();
}

}  // namespace score::gateway_ipc_binding::mw_com
