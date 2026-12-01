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
#ifndef SCORE_GATEWAY_IPC_BINDING_GATEWAY_IPC_BINDING_SERVER_H
#define SCORE_GATEWAY_IPC_BINDING_GATEWAY_IPC_BINDING_SERVER_H

#include "score/result/result.h"

namespace score::gateway_ipc_binding
{

/// \brief Server-side endpoint for the Gateway IPC Binding.
class GatewayIpcBindingServer
{
  public:
    virtual ~GatewayIpcBindingServer() noexcept = default;

    GatewayIpcBindingServer(const GatewayIpcBindingServer&) = delete;
    GatewayIpcBindingServer& operator=(const GatewayIpcBindingServer&) = delete;
    GatewayIpcBindingServer(GatewayIpcBindingServer&&) = delete;
    GatewayIpcBindingServer& operator=(GatewayIpcBindingServer&&) = delete;

    /// \brief Start accepting connections from gateway clients.
    /// \return Success or an error if the endpoint cannot be started.
    [[nodiscard]] virtual Result<void> Start() noexcept = 0;

  protected:
    GatewayIpcBindingServer() = default;
};

}  // namespace score::gateway_ipc_binding

#endif  // SCORE_GATEWAY_IPC_BINDING_GATEWAY_IPC_BINDING_SERVER_H
