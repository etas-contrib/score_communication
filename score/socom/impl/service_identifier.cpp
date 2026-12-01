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
#include "score/socom/impl/service_identifier.h"

#include <tuple>

namespace score::socom
{

bool operator<(const ServiceInstanceIdentifier& lhs, const ServiceInstanceIdentifier& rhs)
{
    return std::tie(lhs.instance, lhs.interface) < std::tie(rhs.instance, rhs.interface);
}

utils::string_registry::StringRegistry& ServiceIdRegistry() noexcept
{
    static utils::string_registry::StringRegistry registry;
    return registry;
}

utils::string_registry::StringRegistry& InstanceIdRegistry() noexcept
{
    static utils::string_registry::StringRegistry registry;
    return registry;
}

}  // namespace score::socom
