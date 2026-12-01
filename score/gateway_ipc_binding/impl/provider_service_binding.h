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
#ifndef SCORE_GATEWAY_IPC_BINDING_IMPL_PROVIDER_SERVICE_BINDING_H
#define SCORE_GATEWAY_IPC_BINDING_IMPL_PROVIDER_SERVICE_BINDING_H

#include "score/gateway_ipc_binding/impl/service_binding.h"
#include "score/mw/com/types.h"
#include "score/socom/client_connector.h"
#include "score/socom/payload.h"
#include "score/socom/runtime.h"

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <type_traits>
#include <vector>

namespace score::gateway_ipc_binding::mw_com
{

/// \brief Provider half of a bridged service: consumes it via SOCom, offers it via mw::com.
///
/// \details Consumes a local SOCom service via `ClientConnector` and publishes received events
///          through a `GenericSkeleton`:
///          - Availability: offers the skeleton while the local SOCom service is `kAvailable` and
///            withdraws it on `kNotAvailable` (recreating the skeleton across unsubscribed cycles,
///            and resetting stale `wanted_by_peer` flags before re-offering a retained skeleton so
///            LoLa's synchronous `PrepareOffer()` replay establishes true active peer interest).
///            Failed skeleton recreation or `OfferService()` rolls back cleanly so a subsequent
///            `kNotAvailable` is a safe no-op and a later `kAvailable` retries.
///          - Subscription: reconciles local SOCom availability and peer receive-handler interest
///            into `ClientConnector::SubscribeEvent(EventMode::kUpdate)` / `UnsubscribeEvent()`,
///            dropping `mutex_` across SOCom calls via per-event `reconciling` serialization.
///          - Payload allocation & delivery: allocates LoLa slots tagged inline in
///            `WritablePayload` with the owning binding, offer/skeleton epoch, and `socom::EventId`
///            (`kLogicErrorUnknownEvent` for out-of-range `event_id`;
///            `kRuntimeErrorSampleAllocationFailed` when the service is not offered, `Allocate()`
///            fails, or returns null). Event updates drop out-of-range `event_id`s, updates
///            arriving while unoffered, unallocated, foreign-binding, stale-epoch, or cross-event
///            payloads, and payloads exceeding `max_payload_size` without calling `Send()`.
///          - Teardown: sets `stopping_`, drains active reconcilers, destroys the SOCom connector,
///            withdraws any active offer via `StopOfferService()`, unsets skeleton handlers, and
///            destroys the skeleton in that order so LoLa handler unregistration never races with
///            an offered skeleton.
class ProviderServiceBinding final : public ServiceBinding
{
  private:
    struct ConstructionToken
    {
    };

  public:
    /// \brief Internal constructor accessible only via Create().
    ProviderServiceBinding(ConstructionToken, ServiceConfig config) noexcept;

    /// \brief Creates the GenericSkeleton and SOCom client connector without offering the service.
    /// \pre `config.role == Role::kProvider` and `Validate(config).has_value()`.
    /// \param runtime SOCom runtime used to create the client connector.
    /// \param config Validated bridged provider service instance configuration.
    /// \retval std::unique_ptr<ProviderServiceBinding> Created binding.
    /// \retval MwComBindingError::kLogicErrorInvalidInstanceSpecifier `instance_specifier` is
    ///         malformed.
    /// \retval MwComBindingError::kRuntimeErrorSampleSizeMismatch A skeleton event's laid-out
    ///         sample size differs from `SampleSize(event)`.
    /// \retval MwComBindingError::kRuntimeErrorServiceSetupFailed Skeleton creation, event lookup,
    ///         handler registration, or SOCom client connector creation failed.
    [[nodiscard]] static Result<std::unique_ptr<ProviderServiceBinding>> Create(score::socom::Runtime& runtime,
                                                                                const ServiceConfig& config) noexcept;

    ~ProviderServiceBinding() noexcept override;

    ProviderServiceBinding(const ProviderServiceBinding&) = delete;
    ProviderServiceBinding& operator=(const ProviderServiceBinding&) = delete;
    ProviderServiceBinding(ProviderServiceBinding&&) = delete;
    ProviderServiceBinding& operator=(ProviderServiceBinding&&) = delete;

    [[nodiscard]] Result<void> Start() noexcept override
    {
        return {};
    }

  private:
    /// \brief Ownership tag and LoLa sample slot stored inline in an allocated `WritablePayload`.
    struct AllocatedSample
    {
        const ProviderServiceBinding* owner;
        std::uint64_t skeleton_epoch;
        score::socom::EventId event_id;
        score::mw::com::SampleAllocateePtr<void> sample;
    };
    static_assert(std::is_nothrow_move_constructible_v<AllocatedSample>);
    static_assert(std::is_nothrow_destructible_v<AllocatedSample>);

    /// \brief Per-event state, indexed by socom::EventId.
    struct Event
    {
        /// \brief Owned by skeleton_, nullptr while the skeleton is torn down.
        score::mw::com::GenericSkeletonEvent* skeleton_event{nullptr};
        std::size_t max_payload_size{0U};
        std::size_t addressed_sample_size{0U};
        /// \brief The peer registered a receive handler, i.e. it wants this event.
        bool wanted_by_peer{false};
        /// \brief The binding currently holds a SOCom subscription for this event.
        bool subscribed{false};
        /// \brief A thread is currently reconciling this event's SOCom subscription.
        bool reconciling{false};
    };

    /// \brief Create `skeleton_` from `config_`, then resolve its events and register handlers.
    /// \details Used both by Create() and to recreate a skeleton that was destroyed while no peer
    ///          held a subscription, see OnServiceStateChange().
    [[nodiscard]] Result<void> CreateSkeleton() noexcept;

    /// \brief Create the SOCom client connector that consumes the local service.
    [[nodiscard]] Result<void> CreateClientConnector(score::socom::Runtime& runtime,
                                                     const ServiceConfig& config) noexcept;

    void OnServiceStateChange(score::socom::ServiceState state) noexcept;
    void HandleServiceUnavailable() noexcept;
    void HandleServiceAvailable() noexcept;

    [[nodiscard]] Result<score::socom::WritablePayload> OnEventPayloadAllocate(score::socom::EventId event_id) noexcept;
    void OnEventUpdate(score::socom::EventId event_id, score::socom::Payload payload) noexcept;
    void OnPeerInterestChange(score::socom::EventId event_id, bool wanted) noexcept;

    /// \brief Bring the SOCom subscription of one event in line with availability and interest.
    /// \details Drops `mutex_` across SOCom `SubscribeEvent()` / `UnsubscribeEvent()` calls and
    ///          serializes per-event transitions via `Event::reconciling`.
    /// \pre Neither `offer_mutex_` nor `mutex_` is held.
    void ReconcileSubscription(score::socom::EventId event_id) noexcept;

    /// \brief Serializes offering, withdrawing, and recreating the mw::com skeleton.
    /// \details `OfferService()` and `StopOfferService()` take the mw::com event notification
    ///          registry lock, and mw::com holds that lock while invoking `OnPeerInterestChange()`,
    ///          which takes `mutex_`. Offering under `mutex_` would therefore form a lock cycle
    ///          with the mw::com message-passing thread. This mutex keeps skeleton lifecycle
    ///          transitions serialized instead and is never taken by `OnPeerInterestChange()` and
    ///          never held across SOCom calls (`SubscribeEvent()` / `UnsubscribeEvent()` /
    ///          connector destruction). Lock order is `offer_mutex_` before `mutex_`.
    std::mutex offer_mutex_;

    /// \brief Leaf mutex guarding binding state shared by SOCom callbacks and LoLa callbacks.
    /// \details Never held while acquiring `offer_mutex_` or calling into SOCom `SubscribeEvent()`
    ///          / `UnsubscribeEvent()` or `OfferService()` / `StopOfferService()`.
    std::mutex mutex_;
    /// \brief Configuration this binding was created from, kept to recreate `skeleton_`.
    ServiceConfig config_;
    /// \brief Absent while no local SOCom service is available and no peer holds a subscription.
    std::optional<score::mw::com::GenericSkeleton> skeleton_;
    std::vector<Event> events_;
    std::uint64_t skeleton_epoch_{0U};
    bool service_available_{false};
    /// \brief True when `skeleton_` was kept alive across `StopOfferService()` or a failed offer
    ///        so stale `wanted_by_peer` flags are cleared before the next `OfferService()`.
    bool skeleton_retained_{false};
    /// \brief Rejects state and peer-interest callbacks once destruction begins.
    bool stopping_{false};
    score::socom::ClientConnector::Uptr client_connector_{};
    /// \brief Notified under `mutex_` when an `Event::reconciling` flag clears.
    std::condition_variable reconcile_cv_{};
};

}  // namespace score::gateway_ipc_binding::mw_com

#endif  // SCORE_GATEWAY_IPC_BINDING_IMPL_PROVIDER_SERVICE_BINDING_H
