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
#include "score/socom/service_interface_definition.h"

#include <score/assert.hpp>

namespace score::socom
{

ServiceInterfaceDefinition::ServiceInterfaceDefinition(ServiceInterfaceIdentifier sif,
                                                       NumOfMethods num_of_methods,
                                                       NumOfEvents num_of_events)
    : interface{sif},
      num_methods{static_cast<std::uint16_t>(num_of_methods)},
      num_events{static_cast<std::uint16_t>(num_of_events)}
{
}

ServiceInterfaceDefinition::ServiceInterfaceDefinition(ServiceInterfaceIdentifier sif) : interface{sif} {}

bool operator==(const ServiceInterfaceDefinition& lhs, const ServiceInterfaceDefinition& rhs)
{
    const auto is_equal = !(lhs < rhs) && !(rhs < lhs);
    SCORE_LANGUAGE_FUTURECPP_ASSERT(!is_equal ||
                                    ((lhs.num_events == rhs.num_events) && (lhs.num_methods == rhs.num_methods)));
    return is_equal;
}

bool operator<(const ServiceInterfaceDefinition& lhs, const ServiceInterfaceDefinition& rhs)
{
    return lhs.interface < rhs.interface;
}

ServerServiceInterfaceDefinition::ServerServiceInterfaceDefinition(const ServiceInterfaceIdentifier& sif,
                                                                   NumOfMethods num_of_methods,
                                                                   NumOfEvents num_of_events)
    : configuration_{sif, num_of_methods, num_of_events}
{
}

ServerServiceInterfaceDefinition::ServerServiceInterfaceDefinition(const ServerServiceInterfaceDefinition& rhs) =
    default;

ServerServiceInterfaceDefinition::ServerServiceInterfaceDefinition(ServerServiceInterfaceDefinition&& rhs) noexcept =
    default;

ServerServiceInterfaceDefinition::operator ServiceInterfaceDefinition() const
{
    return configuration_;
}

std::uint16_t ServerServiceInterfaceDefinition::GetNumMethods() const noexcept
{
    return configuration_.num_methods;
}

std::uint16_t ServerServiceInterfaceDefinition::GetNumEvents() const noexcept
{
    return configuration_.num_events;
}

const ServiceInterfaceIdentifier& ServerServiceInterfaceDefinition::GetInterface() const noexcept
{
    return configuration_.interface;
}

}  // namespace score::socom
