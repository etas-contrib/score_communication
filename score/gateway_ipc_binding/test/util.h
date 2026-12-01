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

#ifndef SCORE_GATEWAY_IPC_BINDING_TEST_UTIL_H
#define SCORE_GATEWAY_IPC_BINDING_TEST_UTIL_H

#include "score/gateway_ipc_binding/gateway_ipc_binding_client.h"
#include "score/socom/callback_mocks.h"
#include "score/socom/client_connector.h"
#include "score/socom/event.h"
#include "score/socom/runtime.h"

#include <gtest/gtest.h>
#include <score/span.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <future>
#include <memory>
#include <utility>

namespace score::gateway_ipc_binding
{

using socom::EventId;

enum class Direction : std::uint8_t
{
    kClientToServer,
    kServerToClient,
};

struct ClientConnectorWithCallbacks
{
    std::promise<void> client_connected_promise{};
    std::promise<void> client_disconnected_promise{};
    socom::ServiceStateChangeCallbackMock mock_service_state_change_cb{};
    socom::EventUpdateCallbackMock mock_event_update_cb{};
    socom::EventPayloadAllocateCallbackMock mock_event_payload_allocate_cb{};
    socom::ClientConnector::Uptr connector{};

    ClientConnectorWithCallbacks() = default;

    ClientConnectorWithCallbacks(socom::Runtime& runtime,
                                 const socom::ServerServiceInterfaceDefinition& configuration,
                                 const score::socom::ServiceInstance& instance);

    void CreateConnector(socom::Runtime& runtime,
                         const socom::ServiceInterfaceDefinition& interface,
                         const score::socom::ServiceInstance& instance);

    void ExpectClientConnected(const socom::ServerServiceInterfaceDefinition& configuration);

    void SubscribeEvent(socom::EventSubscriptionChangeCallbackMock& mock_event_subscription_change_cb,
                        const EventId& event_id);
};

struct ServerConnectorWithCallbacks
{
    socom::MethodCallCallbackMock mock_method_call_cb{};
    socom::EventSubscriptionChangeCallbackMock mock_event_subscription_change_cb{};
    socom::EventRequestUpdateCallbackMock mock_event_request_update_cb{};
    socom::MethodCallPayloadAllocateCallbackMock mock_method_payload_allocate_cb{};
    socom::EnabledServerConnector::Uptr connector{};

    ServerConnectorWithCallbacks(socom::Runtime& runtime,
                                 const socom::ServerServiceInterfaceDefinition& configuration,
                                 const score::socom::ServiceInstance& instance);

    void CreateConnector(socom::Runtime& runtime,
                         const socom::ServerServiceInterfaceDefinition& interface,
                         const score::socom::ServiceInstance& instance);
};

inline auto MatchesServiceDefinition(const socom::ServerServiceInterfaceDefinition& expected)
{
    const auto expected_definition = static_cast<socom::ServiceInterfaceDefinition>(expected);
    return testing::Truly([expected_definition](const auto& actual) {
        const auto actual_definition = static_cast<socom::ServiceInterfaceDefinition>(actual);
        return actual_definition == expected_definition;
    });
}

inline socom::WritablePayload CreatePayload(socom::EnabledServerConnector& connector,
                                            const EventId& event_id,
                                            const score::cpp::span<const std::byte> expected_payload)
{
    auto payload_handle = connector.AllocateEventPayload(event_id);
    SCORE_LANGUAGE_FUTURECPP_ASSERT(payload_handle);
    auto wdata = payload_handle->WritableData();
    SCORE_LANGUAGE_FUTURECPP_ASSERT(wdata.size() >= expected_payload.size());
    std::copy(expected_payload.begin(), expected_payload.end(), wdata.data());
    return std::move(*payload_handle);
}

enum class ConnectionState : std::uint8_t
{
    kConnected,
    kDisconnected,
};

bool WaitOnConnectionState(const GatewayIpcBindingClient& client,
                           ConnectionState expected_state,
                           std::chrono::milliseconds timeout);

}  // namespace score::gateway_ipc_binding

#endif  // SCORE_GATEWAY_IPC_BINDING_TEST_UTIL_H
