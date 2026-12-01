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
#ifndef SCORE_SOCOM_CLIENT_CONNECTOR_H
#define SCORE_SOCOM_CLIENT_CONNECTOR_H

#include "score/socom/event.h"
#include "score/socom/method.h"
#include "score/socom/payload.h"
#include "score/socom/service_interface_definition.h"

#include <score/move_only_function.hpp>

#include <cstdint>
#include <memory>
#include <optional>

namespace score::socom
{

class ClientConnector;

/// Service availability states from the client viewpoint.
enum class ServiceState : std::uint8_t
{
    /// Service is not available.
    kNotAvailable = 0U,
    /// Service is available.
    kAvailable = 1U,
};

/// Callback invoked when service availability changes.
using ServiceStateChangeCallback =
    score::cpp::move_only_function<void(const ClientConnector&, ServiceState, const ServerServiceInterfaceDefinition&)>;

/// Callback invoked on event updates.
using EventUpdateCallback = score::cpp::move_only_function<void(const ClientConnector&, EventId, Payload)>;

/// Callback invoked to allocate event payloads.
using EventPayloadAllocateCallback =
    score::cpp::move_only_function<Result<WritablePayload>(const ClientConnector&, EventId)>;

/// Interface for applications to use a service in the client role.
/// All user callbacks must not block and must not destroy the ClientConnector.
class ClientConnector
{
  public:
    using Uptr = std::unique_ptr<ClientConnector>;

    /// Callback set provided at ClientConnector construction via Runtime::MakeClientConnector().
    struct Callbacks
    {
        ServiceStateChangeCallback on_service_state_change;
        EventUpdateCallback on_event_update;
        EventUpdateCallback on_event_requested_update;
        EventPayloadAllocateCallback on_event_payload_allocate;
    };

    ClientConnector() = default;
    virtual ~ClientConnector() noexcept = default;

    ClientConnector(const ClientConnector&) = delete;
    ClientConnector(ClientConnector&&) = delete;

    ClientConnector& operator=(const ClientConnector&) = delete;
    ClientConnector& operator=(ClientConnector&&) = delete;

    /// Allocates a writable payload for the given method ID via the connected server.
    [[nodiscard]] virtual Result<WritablePayload> AllocateMethodCallPayload(MethodId method_id) noexcept = 0;

    /// Subscribes to an event to receive updates from the connected server.
    virtual Result<void> SubscribeEvent(EventId client_id, EventMode mode) const noexcept = 0;

    /// Unsubscribes from an event to stop receiving updates.
    virtual Result<void> UnsubscribeEvent(EventId client_id) const noexcept = 0;

    /// Requests an event update from the connected server.
    virtual Result<void> RequestEventUpdate(EventId client_id) const noexcept = 0;

    /// Calls a method on the connected server; pass std::nullopt for fire-and-forget.
    [[nodiscard]] virtual Result<MethodInvocation::Uptr>
    CallMethod(MethodId client_id, Payload payload, MethodCallReplyDataOpt reply_data) const noexcept = 0;

    [[nodiscard]] virtual const ServiceInterfaceDefinition& GetConfiguration() const noexcept = 0;
    [[nodiscard]] virtual const ServiceInstance& GetServiceInstance() const noexcept = 0;
    [[nodiscard]] virtual bool IsServiceAvailable() const noexcept = 0;
};

}  // namespace score::socom

#endif  // SCORE_SOCOM_CLIENT_CONNECTOR_H
