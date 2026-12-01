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
#include "score/gateway_ipc_binding/gateway_ipc_binding_mw_com.h"

#include "score/concurrency/thread_pool.h"
#include "score/gateway_ipc_binding/error.h"
#include "score/gateway_ipc_binding/impl/service_binding.h"
#include "score/gateway_ipc_binding/impl/someipd_service_binding.h"
#include "score/mw/log/logging.h"

#include <score/utility.hpp>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace score::gateway_ipc_binding::mw_com
{
namespace
{

/// \brief Log prefix shared by the whole binding.
constexpr std::string_view kLogTag{"[gateway_ipc_binding]"};

/// \brief One ServiceBinding per configured bridged service instance.
using ServiceBindings = std::vector<std::unique_ptr<ServiceBinding>>;

/// \brief Set every configured bridged service up, or none of them.
/// \details Partial setup would leave a link that carries some services and silently drops others,
///          which is harder to diagnose than a startup failure. On error the bindings created so
///          far are destroyed in reverse order.
/// \param runtime SOCom runtime used to create the connectors.
/// \param services Bridged service instances.
/// \param reconcile_executor Shared reconcile executor outliving the returned bindings.
/// \return The bindings, or the first error encountered.
Result<ServiceBindings> MakeServiceBindings(score::socom::Runtime& runtime,
                                            const ServiceConfigs& services,
                                            score::concurrency::Executor& reconcile_executor) noexcept
{
    ServiceBindings bindings{};
    bindings.reserve(services.size());

    for (const auto& service : services)
    {
        auto binding = MakeServiceBinding(runtime, service, reconcile_executor);
        if (!binding.has_value())
        {
            score::mw::log::LogError() << kLogTag << "Failed to set up bridged service" << service.instance_specifier
                                       << ":" << binding.error();
            return MakeUnexpected<ServiceBindings>(std::move(binding).error());
        }
        bindings.push_back(std::move(binding).value());
    }

    return bindings;
}

/// \brief Builds the AddServiceConfiguration argument.
/// \pre Validate() MUST have passed so every event.max_payload_size fits in std::uint32_t.
std::unique_ptr<ServiceConfiguration> BuildServiceConfiguration(
    const ServiceConfigs& services,
    score::cpp::span<const std::byte> gateway_config) noexcept
{
    if (gateway_config.size() > kMaxServiceConfigurationSize)
    {
        score::mw::log::LogError() << kLogTag << "The gateway configuration has" << gateway_config.size()
                                   << "bytes. AddServiceConfiguration carries at most" << kMaxServiceConfigurationSize;
        return nullptr;
    }

    // Too large for the stack.
    auto configuration = std::make_unique<ServiceConfiguration>();
    std::copy(gateway_config.begin(), gateway_config.end(), configuration->gateway_config.data.begin());
    configuration->gateway_config.size = gateway_config.size();

    auto& event_sizes = configuration->event_sizes;
    for (const auto& service : services)
    {
        if (service.role != Role::kConsumer)
        {
            continue;
        }
        for (const auto& event : service.events)
        {
            if (event_sizes.size == BridgedEventSizes::kMaxSize)
            {
                score::mw::log::LogError() << kLogTag << "AddServiceConfiguration carries at most"
                                           << BridgedEventSizes::kMaxSize << "event sizes";
                return nullptr;
            }
            event_sizes.data.at(event_sizes.size) = {service.service_id,
                                                     static_cast<std::uint16_t>(event.id),
                                                     static_cast<std::uint32_t>(event.max_payload_size)};
            ++event_sizes.size;
        }
    }
    return configuration;
}

/// \brief Copy of `configs` with the provider sizes from AddServiceConfiguration filled in.
/// \return std::nullopt unless there is exactly one size per provider event.
std::optional<ServiceConfigs> WithEventSizes(ServiceConfigs configs, const BridgedEventSizes& event_sizes) noexcept
{
    std::map<std::pair<std::uint16_t, MwComEventId>, EventConfig*> unsized_events{};
    for (auto& config : configs)
    {
        if (config.role != Role::kProvider)
        {
            continue;
        }
        for (auto& event : config.events)
        {
            unsized_events.emplace(std::pair{config.service_id, event.id}, &event);
        }
    }
    if ((event_sizes.size != unsized_events.size()) || (event_sizes.size > BridgedEventSizes::kMaxSize))
    {
        score::mw::log::LogError() << kLogTag << "AddServiceConfiguration has" << event_sizes.size << "sizes for"
                                   << unsized_events.size() << "provider events";
        return std::nullopt;
    }

    for (const auto& event_size : score::cpp::span<const BridgedEventSize>{event_sizes.data.data(), event_sizes.size})
    {
        const auto event_it = unsized_events.find({event_size.service_id, MwComEventId{event_size.event_id}});
        if (event_it == unsized_events.end())
        {
            score::mw::log::LogError() << kLogTag << "AddServiceConfiguration has an unknown or repeated event"
                                       << event_size.event_id << "of service" << event_size.service_id;
            return std::nullopt;
        }
        event_it->second->max_payload_size = event_size.max_payload_size;
        unsized_events.erase(event_it);
    }
    return configs;
}

/// \brief Order-insensitive equivalence check for reconnecting gatewayd configurations.
bool IsSameConfiguration(const ServiceConfiguration& lhs, const ServiceConfiguration& rhs) noexcept
{
    if (!(lhs.gateway_config == rhs.gateway_config))
    {
        return false;
    }
    if ((lhs.event_sizes.size > BridgedEventSizes::kMaxSize) || (rhs.event_sizes.size > BridgedEventSizes::kMaxSize) ||
        (lhs.event_sizes.size != rhs.event_sizes.size))
    {
        return false;
    }
    const score::cpp::span<const BridgedEventSize> lhs_sizes{lhs.event_sizes.data.data(), lhs.event_sizes.size};
    const score::cpp::span<const BridgedEventSize> rhs_sizes{rhs.event_sizes.data.data(), rhs.event_sizes.size};
    return std::is_permutation(lhs_sizes.cbegin(), lhs_sizes.cend(), rhs_sizes.cbegin(), rhs_sizes.cend());
}

/// \brief Client flavour of the mw::com binding.
/// \details Consumes SomeipdService and reports it through IsConnected(). The bridged services are
///          symmetric to the server flavour and live for as long as this object does.
class ClientAdapter final : public GatewayIpcBindingClient
{
  public:
    ClientAdapter(std::unique_ptr<score::concurrency::ThreadPool> reconcile_executor,
                  std::unique_ptr<SomeipdServiceConsumer> someipd_service,
                  ServiceBindings services,
                  std::string identifier) noexcept
        : reconcile_executor_{std::move(reconcile_executor)},
          services_{std::move(services)},
          someipd_service_{std::move(someipd_service)},
          identifier_{std::move(identifier)}
    {
    }

    [[nodiscard]] bool IsConnected() const noexcept override
    {
        return someipd_service_->IsConnected();
    }

  private:
    /// \brief Shared reconcile executor injected into ConsumerServiceBinding instances in
    ///        `services_`.
    /// \details Member declaration / teardown invariant (destroyed in reverse order):
    ///          1. `someipd_service_` is destroyed first (stops peer-liveness discovery).
    ///          2. `services_` is destroyed next; each `~ConsumerServiceBinding()` stops its
    ///             discovery, detaches from its peer, and drains any already-posted tasks on
    ///             `reconcile_executor_` while this pool is still alive and running.
    ///          3. `reconcile_executor_` is destroyed last, joining its worker thread only after
    ///             every `ConsumerServiceBinding` is gone.
    std::unique_ptr<score::concurrency::ThreadPool> reconcile_executor_;
    ServiceBindings services_;
    std::unique_ptr<SomeipdServiceConsumer> someipd_service_;
    [[maybe_unused]] std::string identifier_;
};

/// \brief Server flavour of the mw::com binding.
/// \details Provides SomeipdService. Each accepted AddServiceConfiguration call adds the bridged
///          services of one gatewayd.
class ServerAdapter final : public GatewayIpcBindingServer
{
  public:
    ServerAdapter(score::socom::Runtime& runtime,
                  std::string someipd_service_specifier,
                  GatewayConfigHandler handler) noexcept
        : runtime_{runtime},
          someipd_service_specifier_{std::move(someipd_service_specifier)},
          handler_{std::move(handler)}
    {
    }

    [[nodiscard]] Result<void> Start() noexcept override
    {
        if (someipd_service_ != nullptr)
        {
            return MakeUnexpected(MwComBindingError::kLogicErrorAlreadyStarted);
        }

        auto someipd_service = SomeipdServiceProvider::Create(
            someipd_service_specifier_, [this](const ServiceConfiguration& configuration) noexcept {
                return OnServiceConfiguration(configuration);
            });
        if (!someipd_service.has_value())
        {
            return MakeUnexpected<void>(std::move(someipd_service).error());
        }

        const auto offered = someipd_service.value()->Offer();
        if (!offered.has_value())
        {
            return offered;
        }

        someipd_service_ = std::move(someipd_service).value();
        return {};
    }

  private:
    /// \brief Check whether any service in `services` conflicts with already-owned services.
    /// \pre `mutex_` is held.
    [[nodiscard]] bool HasOwnedServiceConflict(const ServiceConfigs& services) const noexcept
    {
        return std::any_of(services.cbegin(), services.cend(), [this](const ServiceConfig& service) noexcept {
            const bool conflicts =
                (owned_service_ids_.find(service.service_id) != owned_service_ids_.cend()) ||
                (owned_instance_specifiers_.find(service.instance_specifier) != owned_instance_specifiers_.cend());
            if (conflicts)
            {
                score::mw::log::LogError()
                    << kLogTag << "Bridged service" << service.instance_specifier << "(service_id" << service.service_id
                    << ") is already owned by an accepted configuration";
            }
            return conflicts;
        });
    }

    /// \brief Handles AddServiceConfiguration.
    /// \details Runs on an mw::com message-passing thread. MUST NOT call anything that waits for
    ///          a reply.
    bool OnServiceConfiguration(const ServiceConfiguration& gatewayd_configuration) noexcept
    {
        // Copy out of shared memory before validating sizes so gatewayd cannot mutate them after
        // the check. Too large for the stack.
        auto configuration = std::make_unique<const ServiceConfiguration>(gatewayd_configuration);
        const auto& gateway_config = configuration->gateway_config;
        if ((gateway_config.size > kMaxServiceConfigurationSize) ||
            (configuration->event_sizes.size > BridgedEventSizes::kMaxSize))
        {
            score::mw::log::LogError() << kLogTag << "AddServiceConfiguration is too large";
            return false;
        }

        const std::lock_guard<std::mutex> lock{mutex_};
        const bool already_accepted =
            std::any_of(accepted_configs_.cbegin(), accepted_configs_.cend(), [&configuration](const auto& accepted) {
                return IsSameConfiguration(*accepted, *configuration);
            });
        if (already_accepted)
        {
            // A restarted gatewayd sends the same configuration again.
            return true;
        }

        bool add_called{false};
        bool add_failed{false};
        ServiceBindings new_bindings{};
        ServiceConfigs candidate_services{};
        const AddBridgedServices add_bridged_services =
            [this, &configuration, &new_bindings, &candidate_services, &add_called, &add_failed](
                const ServiceConfigs& services) noexcept {
                if (add_called)
                {
                    score::mw::log::LogError()
                        << kLogTag << "add_bridged_services called more than once in one handler invocation";
                    new_bindings.clear();
                    candidate_services.clear();
                    add_failed = true;
                    return false;
                }
                add_called = true;

                if (HasOwnedServiceConflict(services))
                {
                    add_failed = true;
                    return false;
                }

                auto sized = WithEventSizes(services, configuration->event_sizes);
                if (!sized.has_value() || !AddToMwComRuntime(sized.value()).has_value())
                {
                    add_failed = true;
                    return false;
                }
                auto bindings = MakeServiceBindings(runtime_, sized.value(), reconcile_executor_);
                if (!bindings.has_value())
                {
                    add_failed = true;
                    return false;
                }
                new_bindings = std::move(bindings).value();
                candidate_services = std::move(sized).value();
                return true;
            };
        if (!handler_(score::cpp::span<const std::byte>{gateway_config.data.data(), gateway_config.size},
                      add_bridged_services) ||
            add_failed)
        {
            return false;
        }

        for (const auto& service : candidate_services)
        {
            owned_service_ids_.insert(service.service_id);
            owned_instance_specifiers_.insert(service.instance_specifier);
        }

        std::vector<ServiceBinding*> bindings_to_start{};
        bindings_to_start.reserve(new_bindings.size());
        for (auto& binding : new_bindings)
        {
            bindings_to_start.push_back(binding.get());
            services_.push_back(std::move(binding));
        }
        accepted_configs_.push_back(std::move(configuration));
        discovery_.Post([bindings_to_start = std::move(bindings_to_start)](const score::cpp::stop_token&) noexcept {
            for (auto* const binding : bindings_to_start)
            {
                // A failure is logged. The service then stays unavailable.
                score::cpp::ignore = binding->Start();
            }
        });
        return true;
    }

    score::socom::Runtime& runtime_;
    std::string someipd_service_specifier_;
    GatewayConfigHandler handler_;
    /// \brief Guards accepted_configs_, owned_*, and services_.
    std::mutex mutex_;
    /// \brief Every accepted AddServiceConfiguration argument.
    std::vector<std::unique_ptr<const ServiceConfiguration>> accepted_configs_{};
    std::set<std::uint16_t> owned_service_ids_{};
    std::set<std::string> owned_instance_specifiers_{};
    /// \brief Shared reconcile executor injected into ConsumerServiceBinding instances in
    ///        `services_`.
    /// \details Member declaration / teardown invariant (destroyed in reverse order):
    ///          1. `someipd_service_` is destroyed first (stops AddServiceConfiguration calls).
    ///          2. `discovery_` is destroyed second (joins discovery worker before any binding in
    ///             `services_` is destroyed).
    ///          3. `services_` is destroyed third; each `~ConsumerServiceBinding()` drains its
    ///             pending reconcile tasks while `reconcile_executor_` is still alive and running.
    ///          4. `reconcile_executor_` is destroyed last, joining its worker thread after every
    ///             `ConsumerServiceBinding` is gone.
    score::concurrency::ThreadPool reconcile_executor_{1U, "ipc_reconcile"};
    ServiceBindings services_{};
    /// \brief Starts consumer service discovery off the AddServiceConfiguration handler thread.
    score::concurrency::ThreadPool discovery_{1U, "ipc_discovery"};
    /// \brief Declared last so it is destroyed first. Its handler uses the members above.
    std::unique_ptr<SomeipdServiceProvider> someipd_service_{};
};

}  // namespace

std::size_t SampleSize(const EventConfig& event) noexcept
{
    constexpr std::size_t kMaxAlignedSize{(std::numeric_limits<std::size_t>::max() / kSampleAlignment) *
                                          kSampleAlignment};
    constexpr std::size_t kMaxAlignablePayload{kMaxAlignedSize - kSamplePrefixSize};
    if (event.max_payload_size > kMaxAlignablePayload)
    {
        return std::numeric_limits<std::size_t>::max();
    }
    const auto unaligned_size = kSamplePrefixSize + event.max_payload_size;
    const auto remainder = unaligned_size % kSampleAlignment;
    // Round up: a mw::com DataTypeMetaInfo::size must be an integer multiple of its alignment.
    return (remainder == 0U) ? unaligned_size : (unaligned_size + (kSampleAlignment - remainder));
}

std::unique_ptr<GatewayIpcBindingClient> CreateClient(score::socom::Runtime& runtime,
                                                      const std::string& someipd_service_specifier,
                                                      const ServiceConfigs& services,
                                                      std::string_view identifier,
                                                      score::cpp::span<const std::byte> gateway_config) noexcept
{
    const auto added = AddToMwComRuntime(services);
    if (!added.has_value())
    {
        score::mw::log::LogError() << kLogTag << "Failed to create mw::com client binding:" << added.error();
        return nullptr;
    }

    const auto configuration = BuildServiceConfiguration(services, gateway_config);
    if (configuration == nullptr)
    {
        return nullptr;
    }

    // Declared before service_bindings so any early return destroys service_bindings first while
    // reconcile_executor is still alive to drain queued reconcile tasks.
    auto reconcile_executor = std::make_unique<score::concurrency::ThreadPool>(1U, "ipc_reconcile");
    auto service_bindings = MakeServiceBindings(runtime, services, *reconcile_executor);
    if (!service_bindings.has_value())
    {
        score::mw::log::LogError() << kLogTag << "Failed to create mw::com client binding:" << service_bindings.error();
        return nullptr;
    }
    for (const auto& binding : service_bindings.value())
    {
        const auto started = binding->Start();
        if (!started.has_value())
        {
            score::mw::log::LogError() << kLogTag << "Failed to create mw::com client binding:" << started.error();
            return nullptr;
        }
    }

    auto someipd_service = SomeipdServiceConsumer::Create(someipd_service_specifier, *configuration);
    if (!someipd_service.has_value())
    {
        score::mw::log::LogError() << kLogTag << "Failed to create mw::com client binding:" << someipd_service.error();
        return nullptr;
    }

    return std::make_unique<ClientAdapter>(std::move(reconcile_executor),
                                           std::move(someipd_service).value(),
                                           std::move(service_bindings).value(),
                                           std::string{identifier});
}

std::unique_ptr<GatewayIpcBindingServer> CreateServer(score::socom::Runtime& runtime,
                                                      std::string someipd_service_specifier,
                                                      GatewayConfigHandler handler) noexcept
{
    if (someipd_service_specifier.empty())
    {
        score::mw::log::LogError()
            << kLogTag << "Failed to create mw::com server binding: empty SomeipdService instance specifier";
        return nullptr;
    }
    if (!handler)
    {
        score::mw::log::LogError() << kLogTag
                                   << "Failed to create mw::com server binding: empty gateway configuration handler";
        return nullptr;
    }

    return std::make_unique<ServerAdapter>(runtime, std::move(someipd_service_specifier), std::move(handler));
}

}  // namespace score::gateway_ipc_binding::mw_com
