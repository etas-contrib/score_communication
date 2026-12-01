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
#ifndef SCORE_GATEWAY_IPC_BINDING_GATEWAY_IPC_BINDING_CLIENT_H
#define SCORE_GATEWAY_IPC_BINDING_GATEWAY_IPC_BINDING_CLIENT_H

namespace score::gateway_ipc_binding
{

/// \brief Client-side endpoint for the Gateway IPC Binding.
class GatewayIpcBindingClient
{
  public:
    virtual ~GatewayIpcBindingClient() noexcept = default;

    GatewayIpcBindingClient(const GatewayIpcBindingClient&) = delete;
    GatewayIpcBindingClient& operator=(const GatewayIpcBindingClient&) = delete;
    GatewayIpcBindingClient(GatewayIpcBindingClient&&) = delete;
    GatewayIpcBindingClient& operator=(GatewayIpcBindingClient&&) = delete;

    /// \brief Returns whether the peer accepted the client connection.
    [[nodiscard]] virtual bool IsConnected() const noexcept = 0;

  protected:
    GatewayIpcBindingClient() = default;
};

}  // namespace score::gateway_ipc_binding

#endif  // SCORE_GATEWAY_IPC_BINDING_GATEWAY_IPC_BINDING_CLIENT_H
