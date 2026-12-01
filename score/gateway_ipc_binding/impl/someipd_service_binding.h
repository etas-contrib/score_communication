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
#ifndef SCORE_GATEWAY_IPC_BINDING_IMPL_SOMEIPD_SERVICE_BINDING_H
#define SCORE_GATEWAY_IPC_BINDING_IMPL_SOMEIPD_SERVICE_BINDING_H

#include "score/gateway_ipc_binding/impl/someipd_service.h"
#include "score/result/result.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

namespace score::gateway_ipc_binding::mw_com
{

/// \brief Provider half of the SomeipdService peer-liveness contract, owned by `someipd`.
/// \details Owns the `SomeipdServiceSkeleton`. Its offered instance is what the consumer half
///          observes. It also handles AddServiceConfiguration.
class SomeipdServiceProvider
{
  private:
    struct ConstructionToken
    {
    };

  public:
    using AddServiceConfigurationHandler = std::function<bool(const ServiceConfiguration&)>;

    /// \brief Internal constructor accessible only via Create().
    SomeipdServiceProvider(ConstructionToken, SomeipdServiceSkeleton skeleton) noexcept;

    /// \brief Creates the SomeipdService skeleton without offering it yet.
    /// \details Destroying the provider waits for any running handler to complete.
    /// \pre `add_service_configuration_handler` is non-empty.
    /// \param instance_specifier mw::com InstanceSpecifier of the SomeipdService instance.
    /// \param add_service_configuration_handler Callback invoked on AddServiceConfiguration calls.
    /// \retval std::unique_ptr<SomeipdServiceProvider> Created provider.
    /// \retval MwComBindingError::kLogicErrorInvalidServiceConfiguration Handler is empty.
    /// \retval MwComBindingError::kLogicErrorInvalidInstanceSpecifier Specifier is invalid.
    /// \retval MwComBindingError::kRuntimeErrorSomeipdServiceCreationFailed Skeleton creation or
    ///         method handler registration failed.
    [[nodiscard]] static Result<std::unique_ptr<SomeipdServiceProvider>> Create(
        const std::string& instance_specifier,
        AddServiceConfigurationHandler add_service_configuration_handler) noexcept;

    /// \brief Withdraws the service offer (`StopOfferService()`) iff `Offer()` succeeded.
    ~SomeipdServiceProvider() noexcept;

    SomeipdServiceProvider(const SomeipdServiceProvider&) = delete;
    SomeipdServiceProvider& operator=(const SomeipdServiceProvider&) = delete;
    SomeipdServiceProvider(SomeipdServiceProvider&&) = delete;
    SomeipdServiceProvider& operator=(SomeipdServiceProvider&&) = delete;

    /// \brief Offers the SomeipdService instance over mw::com.
    /// \retval void Service offered.
    /// \retval MwComBindingError::kRuntimeErrorSomeipdServiceOfferFailed OfferService() failed.
    [[nodiscard]] Result<void> Offer() noexcept;

  private:
    SomeipdServiceSkeleton skeleton_;
};

/// \brief Consumer half of the SomeipdService peer-liveness contract, owned by `gatewayd`.
/// \details Runs `StartFindService` for the peer's `SomeipdService` instance:
///          - On non-empty `handles`, creates a `SomeipdServiceProxy` for `handles.front()` and
///            calls `add_service_configuration(service_configuration)`. `IsConnected()` becomes
///            `true` iff the call succeeds and returns `true`; if proxy creation fails or
///            `add_service_configuration` fails or returns `false`, `IsConnected()` is `false` and
///            no proxy is retained.
///          - Duplicate discovery notifications for the already-connected handle (`handles.front()
///            == active_handle`) are ignored, keeping `IsConnected() == true` without dropping
///            connectivity or recreating the proxy; a distinct handle replaces the connection.
///          - Empty `handles` sets `IsConnected()` to `false` and destroys any active proxy.
class SomeipdServiceConsumer
{
  private:
    struct ConstructionToken
    {
    };

  public:
    /// \brief Internal constructor accessible only via Create().
    SomeipdServiceConsumer(ConstructionToken,
                           std::unique_ptr<const ServiceConfiguration> service_configuration) noexcept;

    /// \brief Starts service discovery for the peer's SomeipdService instance.
    /// \details Discovery runs until destruction; `IsConnected()` may already be true on return.
    /// \param instance_specifier mw::com InstanceSpecifier of the SomeipdService instance.
    /// \param service_configuration Sent via AddServiceConfiguration whenever a proxy connects.
    /// \retval std::unique_ptr<SomeipdServiceConsumer> Created consumer.
    /// \retval MwComBindingError::kLogicErrorInvalidInstanceSpecifier Specifier is invalid or
    ///         undeployed.
    /// \retval MwComBindingError::kRuntimeErrorSomeipdServiceFindFailed Starting discovery failed.
    [[nodiscard]] static Result<std::unique_ptr<SomeipdServiceConsumer>> Create(
        const std::string& instance_specifier,
        const ServiceConfiguration& service_configuration) noexcept;

    ~SomeipdServiceConsumer() noexcept;

    SomeipdServiceConsumer(const SomeipdServiceConsumer&) = delete;
    SomeipdServiceConsumer& operator=(const SomeipdServiceConsumer&) = delete;
    SomeipdServiceConsumer(SomeipdServiceConsumer&&) = delete;
    SomeipdServiceConsumer& operator=(SomeipdServiceConsumer&&) = delete;

    /// \brief True while the peer's SomeipdService instance is available and has accepted the
    ///        service configuration.
    /// \details Read from a different thread than the find-service handler that maintains it.
    [[nodiscard]] bool IsConnected() const noexcept;

  private:
    void OnFindService(score::mw::com::ServiceHandleContainer<score::mw::com::HandleType> handles) noexcept;

    /// \brief Guards discovery state and proxy_ against concurrent handler calls and teardown.
    std::mutex mutex_;
    bool stopping_{false};
    std::uint64_t discovery_epoch_{0U};
    std::optional<score::mw::com::FindServiceHandle> find_handle_{};
    std::optional<score::mw::com::HandleType> active_handle_{};
    std::optional<SomeipdServiceProxy> proxy_{};
    std::atomic<bool> connected_{false};
    std::unique_ptr<const ServiceConfiguration> service_configuration_;
};

}  // namespace score::gateway_ipc_binding::mw_com

#endif  // SCORE_GATEWAY_IPC_BINDING_IMPL_SOMEIPD_SERVICE_BINDING_H
