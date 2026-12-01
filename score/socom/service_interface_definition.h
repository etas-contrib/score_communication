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
#ifndef SCORE_SOCOM_SERVICE_INTERFACE_DEFINITION_H
#define SCORE_SOCOM_SERVICE_INTERFACE_DEFINITION_H

#include "score/socom/event.h"
#include "score/socom/method.h"
#include "score/socom/service_interface_identifier.h"

#include <cstddef>
#include <cstdint>

namespace score::socom
{

/// Strong type for event count construction.
enum class NumOfEvents : std::uint16_t
{
};

/// Strong type for method count construction.
enum class NumOfMethods : std::uint16_t
{
};

inline NumOfEvents ToNumOfEvents(std::size_t value) noexcept
{
    return static_cast<NumOfEvents>(value);
}

inline NumOfMethods ToNumOfMethods(std::size_t value) noexcept
{
    return static_cast<NumOfMethods>(value);
}

/// Service interface configuration for ClientConnector instances.
struct ServiceInterfaceDefinition final
{
    ServiceInterfaceDefinition(ServiceInterfaceIdentifier sif, NumOfMethods num_of_methods, NumOfEvents num_of_events);

    explicit ServiceInterfaceDefinition(ServiceInterfaceIdentifier sif);

    ServiceInterfaceDefinition(const ServiceInterfaceDefinition&) = default;
    ServiceInterfaceDefinition(ServiceInterfaceDefinition&&) noexcept = default;

    ~ServiceInterfaceDefinition() noexcept = default;

    ServiceInterfaceDefinition& operator=(const ServiceInterfaceDefinition&) = delete;
    ServiceInterfaceDefinition& operator=(ServiceInterfaceDefinition&&) = delete;

    const ServiceInterfaceIdentifier interface;
    std::uint16_t num_methods{0U};
    std::uint16_t num_events{0U};
};

bool operator==(const ServiceInterfaceDefinition& lhs, const ServiceInterfaceDefinition& rhs);

bool operator<(const ServiceInterfaceDefinition& lhs, const ServiceInterfaceDefinition& rhs);

/// Service interface configuration for ServerConnector instances.
class ServerServiceInterfaceDefinition final
{
  public:
    ServerServiceInterfaceDefinition(const ServiceInterfaceIdentifier& sif,
                                     NumOfMethods num_of_methods,
                                     NumOfEvents num_of_events);

    ServerServiceInterfaceDefinition(const ServerServiceInterfaceDefinition& rhs);
    ServerServiceInterfaceDefinition(ServerServiceInterfaceDefinition&& rhs) noexcept;

    ~ServerServiceInterfaceDefinition() noexcept = default;

    ServerServiceInterfaceDefinition& operator=(const ServerServiceInterfaceDefinition&) = delete;
    ServerServiceInterfaceDefinition& operator=(ServerServiceInterfaceDefinition&&) = delete;

    /// Implicitly converts this server definition into a ServiceInterfaceDefinition.
    // NOLINTNEXTLINE(google-explicit-constructor): intentional widening conversion to ServiceInterfaceDefinition
    operator ServiceInterfaceDefinition() const;

    [[nodiscard]] std::uint16_t GetNumMethods() const noexcept;
    [[nodiscard]] std::uint16_t GetNumEvents() const noexcept;
    [[nodiscard]] const ServiceInterfaceIdentifier& GetInterface() const noexcept;

  private:
    ServiceInterfaceDefinition configuration_;
};

}  // namespace score::socom

#endif  // SCORE_SOCOM_SERVICE_INTERFACE_DEFINITION_H
