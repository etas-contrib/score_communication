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
#ifndef SCORE_SOCOM_RUNTIME_H
#define SCORE_SOCOM_RUNTIME_H

#include "score/socom/client_connector.h"
#include "score/socom/server_connector.h"
#include "score/socom/service_interface_identifier.h"

#include <memory>

namespace score::socom
{

/// Interface providing access to the SOCom service registry and connector factories.
class Runtime
{
  public:
    using Uptr = std::unique_ptr<Runtime>;

    Runtime() = default;
    virtual ~Runtime() noexcept = default;
    Runtime(const Runtime&) = delete;
    Runtime(Runtime&&) = delete;
    Runtime& operator=(const Runtime&) = delete;
    Runtime& operator=(Runtime&&) = delete;

    /// Creates a new ClientConnector registered for the given interface and instance.
    [[nodiscard]] virtual Result<ClientConnector::Uptr> MakeClientConnector(
        ServiceInterfaceDefinition configuration,
        ServiceInstance instance,
        ClientConnector::Callbacks callbacks) noexcept = 0;

    /// Creates a new DisabledServerConnector registered for the given interface and instance.
    [[nodiscard]] virtual Result<DisabledServerConnector::Uptr> MakeServerConnector(
        ServerServiceInterfaceDefinition configuration,
        ServiceInstance instance,
        DisabledServerConnector::Callbacks callbacks) noexcept = 0;
};

/// Instantiates a new SOCom Runtime.
Runtime::Uptr CreateRuntime();

}  // namespace score::socom

#endif  // SCORE_SOCOM_RUNTIME_H
