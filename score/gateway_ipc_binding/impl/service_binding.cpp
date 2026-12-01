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
#include "score/gateway_ipc_binding/impl/service_binding.h"

#include "score/gateway_ipc_binding/error.h"
#include "score/gateway_ipc_binding/impl/consumer_service_binding.h"
#include "score/gateway_ipc_binding/impl/provider_service_binding.h"
#include "score/gateway_ipc_binding/impl/sample_layout.h"
#include "score/json/json_parser.h"
#include "score/mw/com/runtime.h"
#include "score/mw/log/logging.h"

#include <cstdint>
#include <set>
#include <string_view>
#include <utility>

namespace score::gateway_ipc_binding::mw_com
{
namespace
{

/// \brief Log prefix shared by the whole binding.
constexpr std::string_view kLogTag{"[gateway_ipc_binding]"};
constexpr std::string_view kBridgedServicePrefix{"bridged_"};

bool HasBridgedServicePrefix(const std::string_view value) noexcept
{
    return (value.size() >= kBridgedServicePrefix.size()) &&
           (value.compare(0U, kBridgedServicePrefix.size(), kBridgedServicePrefix) == 0);
}

Result<void> InvalidConfigError(const std::string_view instance_specifier, const std::string_view reason) noexcept
{
    score::mw::log::LogError() << kLogTag << "Invalid configuration of bridged service" << instance_specifier << ":"
                               << reason;
    return MakeUnexpected(MwComBindingError::kLogicErrorInvalidServiceConfiguration);
}

// score::json::Number::As<T>() rejects signed integers and wider unsigned types even when the
// value fits, which aborts in mw::com's config parser. Match mw::com's target integer types.

/// \brief Synthetic mw::com service version (distinct from the SOME/IP interface version).
score::json::Object MwComServiceVersion() noexcept
{
    constexpr std::uint32_t kMajorVersion{1U};
    constexpr std::uint32_t kMinorVersion{0U};
    score::json::Object version{};
    version["major"] = score::json::Number{kMajorVersion};
    version["minor"] = score::json::Number{kMinorVersion};
    return version;
}

/// \brief serviceTypes entry. Named after instance_specifier because AddConfiguration() aborts on
///        duplicate serviceTypeName across calls.
score::json::Object ServiceTypeEntry(const ServiceConfig& config) noexcept
{
    score::json::List events_json{};
    events_json.reserve(config.events.size());
    for (const auto& event : config.events)
    {
        score::json::Object event_json{};
        event_json["eventName"] = event.name;
        event_json["eventId"] = static_cast<std::uint16_t>(event.id);
        events_json.emplace_back(std::move(event_json));
    }
    score::json::Object shm_binding_json{};
    shm_binding_json["binding"] = std::string{"SHM"};
    shm_binding_json["serviceId"] = std::uint16_t{config.service_id};
    shm_binding_json["events"] = std::move(events_json);
    score::json::List bindings_json{};
    bindings_json.emplace_back(std::move(shm_binding_json));

    score::json::Object service_type_json{};
    service_type_json["serviceTypeName"] = config.instance_specifier;
    service_type_json["version"] = MwComServiceVersion();
    service_type_json["bindings"] = std::move(bindings_json);
    return service_type_json;
}

score::json::Object ServiceInstanceEntry(const ServiceConfig& config) noexcept
{
    score::json::List events_json{};
    events_json.reserve(config.events.size());
    for (const auto& event : config.events)
    {
        score::json::Object event_json{};
        event_json["eventName"] = event.name;
        event_json["numberOfSampleSlots"] = static_cast<std::uint16_t>(kNumberOfSampleSlots);
        // Only the peer daemon subscribes.
        event_json["maxSubscribers"] = std::uint8_t{1U};
        events_json.emplace_back(std::move(event_json));
    }
    score::json::Object shm_instance_json{};
    shm_instance_json["instanceId"] = std::uint16_t{config.instance_id};
    shm_instance_json["asil-level"] = std::string{"QM"};
    shm_instance_json["binding"] = std::string{"SHM"};
    shm_instance_json["events"] = std::move(events_json);
    score::json::List instances_json{};
    instances_json.emplace_back(std::move(shm_instance_json));

    score::json::Object service_instance_json{};
    service_instance_json["instanceSpecifier"] = config.instance_specifier;
    service_instance_json["serviceTypeName"] = config.instance_specifier;
    service_instance_json["version"] = MwComServiceVersion();
    service_instance_json["instances"] = std::move(instances_json);
    return service_instance_json;
}

/// \brief mw::com configuration JSON for `services`, with one serviceType per instance.
score::json::Object MwComDeployment(const ServiceConfigs& services) noexcept
{
    score::json::List service_types_json{};
    service_types_json.reserve(services.size());
    score::json::List service_instances_json{};
    service_instances_json.reserve(services.size());
    for (const auto& config : services)
    {
        service_types_json.emplace_back(ServiceTypeEntry(config));
        service_instances_json.emplace_back(ServiceInstanceEntry(config));
    }

    score::json::Object config_json{};
    config_json["serviceTypes"] = std::move(service_types_json);
    config_json["serviceInstances"] = std::move(service_instances_json);
    return config_json;
}

}  // namespace

Result<score::mw::com::InstanceSpecifier> MakeInstanceSpecifier(const std::string& instance_specifier) noexcept
{
    auto specifier = score::mw::com::InstanceSpecifier::Create(std::string{instance_specifier});
    if (!specifier.has_value())
    {
        score::mw::log::LogError() << kLogTag << "Invalid mw::com instance specifier" << instance_specifier << ":"
                                   << specifier.error();
        return MakeUnexpected(MwComBindingError::kLogicErrorInvalidInstanceSpecifier);
    }
    return std::move(specifier).value();
}

Result<void> CheckInstanceIsDeployed(const score::mw::com::InstanceSpecifier& specifier,
                                     const std::string& instance_specifier) noexcept
{
    const auto identifiers = score::mw::com::runtime::ResolveInstanceIDs(specifier);
    if (!identifiers.has_value())
    {
        score::mw::log::LogError() << kLogTag << "Failed to resolve mw::com instance specifier" << instance_specifier
                                   << ":" << identifiers.error();
        return MakeUnexpected(MwComBindingError::kLogicErrorInvalidInstanceSpecifier);
    }
    if (identifiers.value().empty())
    {
        score::mw::log::LogError() << kLogTag << "The mw::com instance specifier" << instance_specifier
                                   << "is not part of the mw::com deployment";
        return MakeUnexpected(MwComBindingError::kLogicErrorInvalidInstanceSpecifier);
    }
    return {};
}

Result<void> Validate(const ServiceConfig& config) noexcept
{
    if (!HasBridgedServicePrefix(config.instance_specifier))
    {
        return InvalidConfigError(config.instance_specifier, "instance specifier does not start with bridged_");
    }
    if (config.events.empty())
    {
        return InvalidConfigError(config.instance_specifier, "no events are configured");
    }

    std::set<std::string_view> seen_event_names{};
    std::set<MwComEventId> seen_event_ids{};
    for (const auto& event : config.events)
    {
        if (event.name.empty())
        {
            return InvalidConfigError(config.instance_specifier, "an event has no name");
        }
        if (!seen_event_names.insert(event.name).second)
        {
            return InvalidConfigError(config.instance_specifier, "an event name is used more than once");
        }
        if (!seen_event_ids.insert(event.id).second)
        {
            return InvalidConfigError(config.instance_specifier, "an event ID is used more than once");
        }
        if (event.max_payload_size > kMaxPayloadLength)
        {
            return InvalidConfigError(config.instance_specifier,
                                      "an event payload is larger than the length prefix can express");
        }
    }

    // Subscribe(0) would succeed but never hand a sample to the application.
    if ((config.role == Role::kConsumer) && (config.max_sample_count == 0U))
    {
        return InvalidConfigError(config.instance_specifier, "max_sample_count is zero");
    }
    if (config.max_sample_count > kNumberOfSampleSlots)
    {
        return InvalidConfigError(config.instance_specifier, "max_sample_count exceeds the sample slots");
    }

    return {};
}

Result<void> AddToMwComRuntime(const ServiceConfigs& services) noexcept
{
    ServiceConfigs undeployed_services{};
    std::set<std::string_view> seen_specifiers{};
    std::set<std::uint16_t> seen_service_ids{};
    for (const auto& config : services)
    {
        auto valid = Validate(config);
        if (!valid.has_value())
        {
            return valid;
        }
        if (!seen_specifiers.insert(config.instance_specifier).second)
        {
            return InvalidConfigError(config.instance_specifier, "the instance specifier is used twice");
        }
        if (!seen_service_ids.insert(config.service_id).second)
        {
            return InvalidConfigError(config.instance_specifier, "the service ID is used twice");
        }
        auto specifier = MakeInstanceSpecifier(config.instance_specifier);
        if (!specifier.has_value())
        {
            return MakeUnexpected<void>(std::move(specifier).error());
        }
        const auto resolved_ids = score::mw::com::runtime::ResolveInstanceIDs(specifier.value());
        if (!resolved_ids.has_value() || resolved_ids.value().empty())
        {
            undeployed_services.push_back(config);
        }
    }

    if (!undeployed_services.empty())
    {
        const auto added =
            score::mw::com::runtime::AddConfiguration(score::json::Any{MwComDeployment(undeployed_services)});
        if (!added.has_value())
        {
            score::mw::log::LogError() << kLogTag << "Failed to add the bridged services to mw::com:" << added.error();
            return MakeUnexpected(MwComBindingError::kRuntimeErrorServiceSetupFailed);
        }
    }
    return {};
}

Result<std::unique_ptr<ServiceBinding>> MakeServiceBinding(score::socom::Runtime& runtime,
                                                           const ServiceConfig& config,
                                                           score::concurrency::Executor& reconcile_executor) noexcept
{
    auto valid = Validate(config);
    if (!valid.has_value())
    {
        return MakeUnexpected<std::unique_ptr<ServiceBinding>>(std::move(valid).error());
    }

    if (config.role == Role::kProvider)
    {
        auto binding = ProviderServiceBinding::Create(runtime, config);
        if (!binding.has_value())
        {
            return MakeUnexpected<std::unique_ptr<ServiceBinding>>(std::move(binding).error());
        }
        return std::unique_ptr<ServiceBinding>{std::move(binding).value()};
    }

    auto binding = ConsumerServiceBinding::Create(runtime, config, reconcile_executor);
    if (!binding.has_value())
    {
        return MakeUnexpected<std::unique_ptr<ServiceBinding>>(std::move(binding).error());
    }
    return std::unique_ptr<ServiceBinding>{std::move(binding).value()};
}

}  // namespace score::gateway_ipc_binding::mw_com
