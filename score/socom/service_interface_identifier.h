/********************************************************************************
 * Copyright (c) 2025 Contributors to the Eclipse Foundation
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
#ifndef SCORE_SOCOM_SERVICE_INTERFACE_IDENTIFIER_H
#define SCORE_SOCOM_SERVICE_INTERFACE_IDENTIFIER_H

// Include <cstdint> first because score_baselibs's registry_string_view.h uses std::intptr_t without including it.
#include <cstdint>

#include "score/utils/string_registry/registry_string_view.h"
#include "score/utils/string_registry/string_registry.h"

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

namespace score::socom
{

// Global singleton registries for service and instance identifiers.
utils::string_registry::StringRegistry& ServiceIdRegistry() noexcept;
utils::string_registry::StringRegistry& InstanceIdRegistry() noexcept;

using utils::string_registry::LiteralTag;

/// Service instance identification information.
class ServiceInstance final
{
  public:
    using Id = utils::string_registry::RegistryStringView;

    /// String-based service instance identifier.
    Id id;

    explicit ServiceInstance(Id new_id) noexcept : id{new_id} {}

    explicit ServiceInstance(std::string_view new_id) : id{score::socom::InstanceIdRegistry().Insert(new_id).first} {}

    ServiceInstance(std::string_view new_id, LiteralTag is_static_string_literal)
        : id{score::socom::InstanceIdRegistry().Insert(new_id, is_static_string_literal).first}
    {
    }

    explicit ServiceInstance(std::string&& new_id)
        : id{score::socom::InstanceIdRegistry().Insert(std::move(new_id)).first}
    {
    }
};

inline bool operator==(const ServiceInstance& lhs, const ServiceInstance& rhs)
{
    return lhs.id == rhs.id;
}

inline bool operator<(const ServiceInstance& lhs, const ServiceInstance& rhs)
{
    return lhs.id < rhs.id;
}

/// Service interface identification information.
struct ServiceInterfaceIdentifier
{
    using Id = utils::string_registry::RegistryStringView;

    /// Semantic version of a service interface.
    struct Version
    {
        /// Major version must match exactly for service interface compatibility.
        std::uint16_t major;
        /// Client minor version must be less than or equal to server minor version.
        std::uint16_t minor;
    };

    Id id;
    Version version;

    ServiceInterfaceIdentifier(Id new_id, Version new_version) noexcept : id{new_id}, version{new_version} {}

    ServiceInterfaceIdentifier(std::string_view new_id, Version new_version)
        : id{score::socom::ServiceIdRegistry().Insert(new_id).first}, version{new_version}
    {
    }

    ServiceInterfaceIdentifier(std::string_view new_id, LiteralTag is_static_string_literal, Version new_version)
        : id{score::socom::ServiceIdRegistry().Insert(new_id, is_static_string_literal).first}, version{new_version}
    {
    }

    ServiceInterfaceIdentifier(std::string&& new_id, Version new_version)
        : id{score::socom::ServiceIdRegistry().Insert(std::move(new_id)).first}, version{new_version}
    {
    }
};

inline bool operator==(const ServiceInterfaceIdentifier::Version& lhs, const ServiceInterfaceIdentifier::Version& rhs)
{
    return (std::tie(lhs.major, lhs.minor) == std::tie(rhs.major, rhs.minor));
}

inline bool operator<(const ServiceInterfaceIdentifier::Version& lhs, const ServiceInterfaceIdentifier::Version& rhs)
{
    return (std::tie(lhs.major, lhs.minor) < std::tie(rhs.major, rhs.minor));
}

inline bool operator==(const ServiceInterfaceIdentifier& lhs, const ServiceInterfaceIdentifier& rhs)
{
    return (std::tie(lhs.id, lhs.version) == std::tie(rhs.id, rhs.version));
}

inline bool operator<(const ServiceInterfaceIdentifier& lhs, const ServiceInterfaceIdentifier& rhs)
{
    return (std::tie(lhs.id, lhs.version) < std::tie(rhs.id, rhs.version));
}

}  // namespace score::socom

template <>
struct std::hash<score::socom::ServiceInstance>
{
    std::size_t operator()(const score::socom::ServiceInstance& s) const noexcept
    {
        return std::hash<score::utils::string_registry::RegistryStringView>{}(s.id);
    }
};

template <>
struct std::hash<score::socom::ServiceInterfaceIdentifier>
{
    std::size_t operator()(const score::socom::ServiceInterfaceIdentifier& s) const noexcept
    {
        const std::size_t h1 = std::hash<score::utils::string_registry::RegistryStringView>{}(s.id);
        const std::size_t h2 = std::hash<std::uint16_t>{}(s.version.major);
        const std::size_t h3 = std::hash<std::uint16_t>{}(s.version.minor);
        const auto combined_hash = h1 ^ (h2 << 1U) ^ (h3 << 2U);
        return combined_hash;
    }
};

#endif  // SCORE_SOCOM_SERVICE_INTERFACE_IDENTIFIER_H
