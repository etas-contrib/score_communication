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
#ifndef SCORE_SOCOM_SERVER_CONNECTOR_H
#define SCORE_SOCOM_SERVER_CONNECTOR_H

#include "score/socom/event.h"
#include "score/socom/method.h"
#include "score/socom/payload.h"
#include "score/socom/service_interface_definition.h"

#include <score/move_only_function.hpp>

#include <memory>

namespace score::socom
{

class DisabledServerConnector;
class EnabledServerConnector;

/// Callback invoked when event subscription state changes on the server side.
using EventSubscriptionChangeCallback =
    score::cpp::move_only_function<void(EnabledServerConnector&, EventId, EventState)>;

/// Callback invoked when a client requests an event update.
using EventRequestUpdateCallback = score::cpp::move_only_function<void(EnabledServerConnector&, EventId)>;

/// Callback invoked when a client calls a method on the server.
using MethodCallCallback = score::cpp::move_only_function<
    MethodInvocation::Uptr(EnabledServerConnector&, MethodId, Payload, MethodCallReplyDataOpt)>;

/// Callback invoked to allocate a writable method call payload on the server.
using MethodCallPayloadAllocateCallback =
    score::cpp::move_only_function<score::Result<WritablePayload>(EnabledServerConnector&, MethodId)>;

/// Common read-only configuration access for disabled and enabled server connectors.
class ConfigurationGetter
{
  public:
    ConfigurationGetter() = default;
    virtual ~ConfigurationGetter() noexcept = default;

    ConfigurationGetter(const ConfigurationGetter&) = delete;
    ConfigurationGetter(ConfigurationGetter&&) = delete;

    ConfigurationGetter& operator=(const ConfigurationGetter&) = delete;
    ConfigurationGetter& operator=(ConfigurationGetter&&) = delete;

    [[nodiscard]] virtual const ServerServiceInterfaceDefinition& GetConfiguration() const noexcept = 0;
    [[nodiscard]] virtual const ServiceInstance& GetServiceInstance() const noexcept = 0;
};

/// Server connector that is registered in the runtime but not yet visible to clients.
class DisabledServerConnector : public ConfigurationGetter
{
  public:
    using Uptr = std::unique_ptr<DisabledServerConnector>;

    DisabledServerConnector() = default;
    ~DisabledServerConnector() noexcept override = default;

    DisabledServerConnector(const DisabledServerConnector&) = delete;
    DisabledServerConnector(DisabledServerConnector&&) = delete;

    DisabledServerConnector& operator=(const DisabledServerConnector&) = delete;
    DisabledServerConnector& operator=(DisabledServerConnector&&) = delete;

    /// Callback set provided at construction via Runtime::MakeServerConnector().
    struct Callbacks
    {
        MethodCallCallback on_method_call;
        EventSubscriptionChangeCallback on_event_subscription_change;
        EventRequestUpdateCallback on_event_update_request;
        MethodCallPayloadAllocateCallback on_method_call_payload_allocate;
    };

    /// Makes the service available to matching clients and transitions to EnabledServerConnector.
    [[nodiscard]] static std::unique_ptr<EnabledServerConnector> Enable(
        std::unique_ptr<DisabledServerConnector> connector);

  protected:
    virtual EnabledServerConnector* Enable() = 0;
};

/// Server connector that is enabled and visible to connected clients.
class EnabledServerConnector : public ConfigurationGetter
{
  public:
    using Uptr = std::unique_ptr<EnabledServerConnector>;

    EnabledServerConnector() = default;
    ~EnabledServerConnector() noexcept override = default;

    EnabledServerConnector(const EnabledServerConnector&) = delete;
    EnabledServerConnector(EnabledServerConnector&&) = delete;

    EnabledServerConnector& operator=(const EnabledServerConnector&) = delete;
    EnabledServerConnector& operator=(EnabledServerConnector&&) = delete;

    /// Disconnects all clients and transitions back to DisabledServerConnector.
    [[nodiscard]] static std::unique_ptr<DisabledServerConnector> Disable(
        std::unique_ptr<EnabledServerConnector> connector) noexcept;

    /// Allocates a writable event payload via a subscribed client.
    [[nodiscard]] virtual Result<WritablePayload> AllocateEventPayload(EventId event_id) noexcept = 0;

    /// Publishes an event payload to all subscribed clients.
    virtual Result<void> UpdateEvent(EventId server_id, Payload payload) noexcept = 0;

    /// Publishes an event payload to clients that requested an update.
    virtual Result<void> UpdateRequestedEvent(EventId server_id, Payload payload) noexcept = 0;

    /// Returns the effective event subscription mode for the given event ID.
    [[nodiscard]] virtual Result<EventMode> GetEventMode(EventId server_id) const noexcept = 0;

  protected:
    virtual DisabledServerConnector* Disable() noexcept = 0;
};

}  // namespace score::socom

#endif  // SCORE_SOCOM_SERVER_CONNECTOR_H
