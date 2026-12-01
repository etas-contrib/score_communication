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
#ifndef SCORE_GATEWAY_IPC_BINDING_IMPL_SERVICE_BINDING_H
#define SCORE_GATEWAY_IPC_BINDING_IMPL_SERVICE_BINDING_H

#include "score/concurrency/executor.h"
#include "score/gateway_ipc_binding/gateway_ipc_binding_mw_com.h"
#include "score/mw/com/types.h"
#include "score/result/result.h"
#include "score/socom/runtime.h"

#include <memory>
#include <string>

namespace score::gateway_ipc_binding::mw_com
{

/// \brief One bridged SOME/IP service instance, transported over `mw::com`.
/// \details The two flavours are `ProviderServiceBinding` and `ConsumerServiceBinding`. Both
///          daemons hold providers and consumers at the same time for different services, so this
///          base class lets `ClientAdapter` and `ServerAdapter` store them in one vector.
class ServiceBinding
{
  public:
    ServiceBinding() = default;
    virtual ~ServiceBinding() noexcept = default;

    ServiceBinding(const ServiceBinding&) = delete;
    ServiceBinding& operator=(const ServiceBinding&) = delete;
    ServiceBinding(ServiceBinding&&) = delete;
    ServiceBinding& operator=(ServiceBinding&&) = delete;

    /// \brief Start the mw::com service discovery of a consumer. A provider has none.
    /// \details MUST be called once. MUST NOT run on an mw::com message-passing thread.
    [[nodiscard]] virtual Result<void> Start() noexcept = 0;
};

/// \brief Validate a bridged service configuration before setting it up.
/// \details Rejects configurations where:
///          - `instance_specifier` does not start with `"bridged_"` (case-sensitive prefix),
///          - `events` is empty,
///          - any event has an empty `name`, duplicate `name`, duplicate `id`, or
///            `max_payload_size > kMaxPayloadLength`,
///          - `max_sample_count == 0` when `role == Role::kConsumer` (`0` is allowed on
///            `Role::kProvider`), or `max_sample_count > kNumberOfSampleSlots` (`20`) on either
///            role.
/// \param config Bridged service instance to check.
/// \return Success, or MwComBindingError::kLogicErrorInvalidServiceConfiguration.
[[nodiscard]] Result<void> Validate(const ServiceConfig& config) noexcept;

/// \brief Turn a configured string into a mw::com InstanceSpecifier.
/// \param instance_specifier Value of ServiceConfig::instance_specifier.
/// \return The specifier, or MwComBindingError::kLogicErrorInvalidInstanceSpecifier.
[[nodiscard]] Result<score::mw::com::InstanceSpecifier> MakeInstanceSpecifier(
    const std::string& instance_specifier) noexcept;

/// \brief Check that the mw::com deployment actually knows the instance.
/// \details `StartFindService()` accepts a well-formed specifier that resolves to no instance at
///          all and then simply never reports anything. Resolving up front turns that silent
///          misconfiguration into an error at construction time, symmetric to the provider side,
///          where `Create()` already fails for an unknown instance.
/// \param specifier Specifier to resolve.
/// \param instance_specifier Its configured string form, for the error message.
/// \return Success, or MwComBindingError::kLogicErrorInvalidInstanceSpecifier when
///         `runtime::ResolveInstanceIDs` returns an error or an empty vector.
[[nodiscard]] Result<void> CheckInstanceIsDeployed(const score::mw::com::InstanceSpecifier& specifier,
                                                   const std::string& instance_specifier) noexcept;

/// \brief Validate `services` and register any undeployed instances with the mw::com runtime.
/// \details Rejects invalid service entries or duplicate `instance_specifier` / `service_id`
///          values before modifying the runtime. Undeployed instances are registered as SHM
///          deployments (`version 1.0`, `"asil-level": "QM"`, `numberOfSampleSlots = 20`,
///          `maxSubscribers = 1`).
/// \retval void All services are valid and deployed.
/// \retval MwComBindingError::kLogicErrorInvalidServiceConfiguration A service entry is invalid
///         or `services` contains duplicate `instance_specifier` or `service_id` values.
/// \retval MwComBindingError::kLogicErrorInvalidInstanceSpecifier An `instance_specifier` cannot
///         be parsed by `mw::com::InstanceSpecifier`.
/// \retval MwComBindingError::kRuntimeErrorServiceSetupFailed Extending the mw::com runtime
///         configuration failed.
[[nodiscard]] Result<void> AddToMwComRuntime(const ServiceConfigs& services) noexcept;

/// \brief Create the binding half this peer implements for one bridged service instance.
/// \details Sets up the provider or consumer endpoint eagerly according to `config.role`; consumer
///          service discovery starts later on `ServiceBinding::Start()`.
/// \param runtime SOCom runtime used to create the connector.
/// \param config Bridged service instance to set up.
/// \param reconcile_executor Shared executor used by consumer bindings to reconcile subscriptions
///        triggered synchronously from LoLa receive handlers. Must outlive the returned binding.
/// \return Created binding, or the validation / setup error encountered.
[[nodiscard]] Result<std::unique_ptr<ServiceBinding>> MakeServiceBinding(
    score::socom::Runtime& runtime,
    const ServiceConfig& config,
    score::concurrency::Executor& reconcile_executor) noexcept;

}  // namespace score::gateway_ipc_binding::mw_com

#endif  // SCORE_GATEWAY_IPC_BINDING_IMPL_SERVICE_BINDING_H
