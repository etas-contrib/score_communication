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
#ifndef SCORE_GATEWAY_IPC_BINDING_IMPL_CONSUMER_SERVICE_BINDING_H
#define SCORE_GATEWAY_IPC_BINDING_IMPL_CONSUMER_SERVICE_BINDING_H

#include "score/concurrency/executor.h"
#include "score/gateway_ipc_binding/impl/service_binding.h"
#include "score/mw/com/types.h"
#include "score/socom/runtime.h"
#include "score/socom/server_connector.h"

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace score::gateway_ipc_binding::mw_com
{

/// \brief Consumer half of a bridged service: receives it via mw::com, offers it via SOCom.
///
/// \details Owns a `GenericProxy` and a SOCom `ServerConnector` for the same service:
///          - Discovery handle transitions (serialized across concurrent notifications):
///            - Empty `handles` detaches from the active peer and disables the SOCom connector.
///            - Duplicate notification for the already-attached handle (`handles.front() ==
///              active_handle`) is ignored without disabling the connector or recreating the proxy.
///            - Notification with a distinct handle (`!(handles.front() == active_handle)`) while
///              attached detaches from the old handle first and then attaches to `handles.front()`.
///          - Enables the SOCom connector only while the peer's `GenericSkeleton` is offered and
///            every configured event exists on the proxy with
///            `peer_sample_size >= kSamplePrefixSize + configured_max_payload_size`, adopting
///            `peer_sample_size - kSamplePrefixSize` as `max_payload_size`.
///          - Propagates local SOCom event subscriptions (including those requested synchronously
///            inside `Enable()`) to `GenericProxyEvent::Subscribe(max_sample_count)` and registers
///            a receive handler.
///          - Drains received samples from `GetNewSamples()` under a per-event mutex, reads the
///            8-byte prefix, and forwards payloads up to `max_payload_size` via `UpdateEvent()`,
///            dropping null samples or samples whose encoded length exceeds `max_payload_size`.
///          - Stops discovery, unsets active proxy receive handlers, disables the SOCom connector,
///            unsubscribes those proxy events, and drains any deferred reconcile tasks posted to
///            the injected executor on destruction.
class ConsumerServiceBinding final : public ServiceBinding
{
  private:
    struct ConstructionToken
    {
    };

  public:
    /// \brief Internal constructor accessible only via Create().
    ConsumerServiceBinding(ConstructionToken,
                           const std::vector<EventConfig>& events,
                           std::size_t max_sample_count,
                           std::string instance_specifier,
                           score::mw::com::InstanceSpecifier specifier,
                           score::concurrency::Executor& reconcile_executor) noexcept;

    /// \brief Creates the disabled SOCom server connector without starting mw::com discovery.
    /// \pre `config.role == Role::kConsumer` and `Validate(config).has_value()`.
    /// \param runtime SOCom runtime used to create the server connector.
    /// \param config Validated bridged consumer service instance configuration.
    /// \param reconcile_executor Shared executor used to run subscription reconciliation off the
    ///        LoLa receive-handler thread when a SOCom callback fires synchronously inside
    ///        `UpdateEvent()`. Must outlive this binding and remain active while it is destroyed.
    /// \retval std::unique_ptr<ConsumerServiceBinding> Created binding with disabled connector.
    /// \retval MwComBindingError::kLogicErrorInvalidInstanceSpecifier `instance_specifier` is
    ///         malformed or not deployed in the mw::com runtime.
    /// \retval MwComBindingError::kRuntimeErrorServiceSetupFailed Creating the SOCom server
    ///         connector failed.
    [[nodiscard]] static Result<std::unique_ptr<ConsumerServiceBinding>> Create(
        score::socom::Runtime& runtime,
        const ServiceConfig& config,
        score::concurrency::Executor& reconcile_executor) noexcept;

    ~ConsumerServiceBinding() noexcept override;

    ConsumerServiceBinding(const ConsumerServiceBinding&) = delete;
    ConsumerServiceBinding& operator=(const ConsumerServiceBinding&) = delete;
    ConsumerServiceBinding(ConsumerServiceBinding&&) = delete;
    ConsumerServiceBinding& operator=(ConsumerServiceBinding&&) = delete;

    /// \brief Starts mw::com service discovery for the peer's GenericSkeleton.
    /// \details Discovery runs until this object is destroyed; the handler may fire before this
    ///          call returns.
    /// \retval void Discovery started.
    /// \retval MwComBindingError::kLogicErrorAlreadyStarted `Start()` was already called.
    /// \retval MwComBindingError::kRuntimeErrorServiceFindFailed Starting discovery failed.
    [[nodiscard]] Result<void> Start() noexcept override;

  private:
    /// \brief Per-event state, indexed by socom::EventId.
    struct Event
    {
        Event(std::string event_name, std::size_t configured_payload_size, std::size_t sample_count)
            : name{std::move(event_name)},
              configured_max_payload_size{configured_payload_size},
              max_sample_count{sample_count}
        {
            sample_batch.reserve(max_sample_count);
        }

        ~Event() = default;
        Event(const Event&) = delete;
        Event& operator=(const Event&) = delete;
        Event(Event&&) = delete;
        Event& operator=(Event&&) = delete;

        const std::string name;
        /// \brief Minimum payload size expected from config (set by gatewayd; 0 in someipd, which
        ///        does not know sizes up front).
        const std::size_t configured_max_payload_size;
        const std::size_t max_sample_count;
        /// \brief Actual max payload size read from the provider's GenericProxyEvent when the
        ///        proxy connects.
        std::size_t max_payload_size{0U};
        /// \brief Owned by proxy_, nullptr while the peer's service is not available.
        score::mw::com::GenericProxyEvent* proxy_event{nullptr};
        /// \brief Serializes receive-handler execution and GetNewSamples() for this event.
        std::mutex rx_mutex{};
        /// \brief Pre-reserved buffer drained by GetNewSamples() before forwarding to SOCom.
        std::vector<score::mw::com::SamplePtr<void>> sample_batch{};
        /// \brief A local application is subscribed to this event.
        bool wanted_locally{false};
        /// \brief The binding currently holds a mw::com subscription for this event.
        bool subscribed{false};
        /// \brief A thread is currently reconciling this event's mw::com subscription.
        bool reconciling{false};
    };

    /// \brief Create the SOCom server connector, left disabled.
    [[nodiscard]] Result<void> CreateServerConnector(score::socom::Runtime& runtime,
                                                     const ServiceConfig& config) noexcept;

    void OnFindService(score::mw::com::ServiceHandleContainer<score::mw::com::HandleType> handles) noexcept;

    /// \brief Build the proxy for a discovered handle and enable the SOCom connector.
    void AttachToPeer(score::mw::com::HandleType handle, std::uint64_t expected_epoch) noexcept;

    /// \brief Resolve every configured event on `proxy` and validate its peer sample size.
    /// \return Resolved `(proxy_event, max_payload_size)` per event, or `std::nullopt` on mismatch.
    [[nodiscard]] std::optional<std::vector<std::pair<score::mw::com::GenericProxyEvent*, std::size_t>>>
    ResolveProxyEvents(const score::mw::com::GenericProxy& proxy) const noexcept;

    /// \brief Return whether an event should hold an active mw::com subscription right now.
    /// \pre mutex_ is held.
    [[nodiscard]] bool IsSubscriptionDesired(const Event& event) const noexcept;

    /// \brief Return whether received samples for an event should be read and forwarded right now.
    /// \pre mutex_ is held.
    [[nodiscard]] bool CanReceiveSamples(const Event& event) const noexcept;

    /// \brief Tear the enabled connector and the proxy down.
    /// \details Also used by the destructor, hence the separate function.
    void DetachFromPeer() noexcept;

    /// \brief Detach subscribed events and the enabled connector while `lifecycle_mutex_` is held,
    ///        returning any active proxy so the caller destroys it after releasing binding locks.
    /// \pre lifecycle_mutex_ is held.
    [[nodiscard]] std::optional<score::mw::com::GenericProxy> DetachFromPeerLocked() noexcept;

    void OnEventSubscriptionChange(score::socom::EventId event_id, bool subscribed) noexcept;
    void OnSamplesAvailable(score::socom::EventId event_id) noexcept;
    void OnPendingReconcileTaskFinished() noexcept;

    /// \brief Bring the mw::com subscription of one event in line with the local demand.
    /// \details Subscribing is deferred until the SOCom connector is enabled, because subscription
    ///          callbacks can fire from within `Enable()` itself. `Subscribe()`, `Unsubscribe()`,
    ///          `SetReceiveHandler()`, and `UnsetReceiveHandler()` run with `mutex_` unlocked;
    ///          per-event `Event::reconciling` serializes transitions for the same event.
    /// \pre `mutex_` is not held, this thread holds no `Event::rx_mutex`, and this thread is not
    ///      executing a mw::com receive handler.
    void ReconcileSubscription(score::socom::EventId event_id) noexcept;

    /// \brief Execute one subscribe transition for `event` while `lock` starts locked and returns
    ///        locked.
    /// \return False when reconciliation should stop immediately (e.g. subscribe/handler failure).
    bool TrySubscribeLocked(score::socom::EventId event_id, Event& event, std::unique_lock<std::mutex>& lock) noexcept;

    /// \brief Serializes `AttachToPeer()` against `DetachFromPeer()`.
    /// \details Held across `DisabledServerConnector::Enable()`, initial `ReconcileSubscription()`
    ///          in `AttachToPeer()`, `EnabledServerConnector::Disable()`, and teardown
    ///          `UnsetReceiveHandler()` / `Unsubscribe()`. SOCom holds its connector locks while
    ///          invoking subscription callbacks, so no callback or receive handler ever takes this
    ///          mutex. Never held across `GenericProxy` construction or destruction.
    std::mutex lifecycle_mutex_;

    /// \brief Leaf mutex guarding binding state shared by discovery, SOCom callbacks, and receive
    ///        handlers.
    /// \details Never held while acquiring another mutex or calling into mw::com or SOCom. Lock
    ///          order is `lifecycle_mutex_` before `mutex_`, and `Event::rx_mutex` before `mutex_`.
    ///          Neither `lifecycle_mutex_` nor `mutex_` may be held while a `GenericProxy` is
    ///          created or destroyed because mw::com holds its service discovery lock across
    ///          `OnFindService()`.
    std::mutex mutex_;
    std::deque<Event> events_{};
    std::string instance_specifier_;
    score::mw::com::InstanceSpecifier specifier_;
    bool started_{false};
    bool stopping_{false};
    bool detaching_{false};
    std::uint64_t discovery_epoch_{0U};
    std::size_t pending_reconcile_tasks_{0U};
    std::optional<score::mw::com::FindServiceHandle> find_handle_{};
    std::optional<score::mw::com::HandleType> active_handle_{};
    std::optional<score::mw::com::GenericProxy> proxy_{};
    /// \brief Exactly one of the two is set except while enabling, detaching, or destroying.
    score::socom::DisabledServerConnector::Uptr disabled_connector_{};
    score::socom::EnabledServerConnector::Uptr enabled_connector_{};
    /// \brief Notified under `mutex_` when an `Event::reconciling` flag clears or
    ///        `pending_reconcile_tasks_` reaches zero.
    std::condition_variable reconcile_cv_{};
    /// \brief Shared executor owned by the caller/adapter that runs subscription reconciliation off
    ///        the LoLa receive-handler thread when a SOCom callback fires synchronously inside
    ///        `UpdateEvent()`. Must outlive this binding and remain active while it is destroyed.
    score::concurrency::Executor& reconcile_executor_;
};

}  // namespace score::gateway_ipc_binding::mw_com

#endif  // SCORE_GATEWAY_IPC_BINDING_IMPL_CONSUMER_SERVICE_BINDING_H
