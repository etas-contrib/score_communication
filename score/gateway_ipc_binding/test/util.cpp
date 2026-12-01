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

#include "score/gateway_ipc_binding/test/util.h"

#include "score/gateway_ipc_binding/test/test_constants.h"

#include <gmock/gmock.h>

#include <chrono>
#include <thread>

using ::testing::_;
using ::testing::AtMost;

namespace score::gateway_ipc_binding
{

ClientConnectorWithCallbacks::ClientConnectorWithCallbacks(socom::Runtime& runtime,
                                                           const socom::ServerServiceInterfaceDefinition& configuration,
                                                           const score::socom::ServiceInstance& instance)
{
    ExpectClientConnected(configuration);
    CreateConnector(runtime, configuration, instance);

    EXPECT_EQ(client_connected_promise.get_future().wait_for(kVeryLongTimeout), std::future_status::ready);
}

void ClientConnectorWithCallbacks::CreateConnector(socom::Runtime& runtime,
                                                   const socom::ServiceInterfaceDefinition& interface,
                                                   const score::socom::ServiceInstance& instance)
{
    score::socom::ClientConnector::Callbacks callbacks{
        mock_service_state_change_cb.AsFunction(),
        mock_event_update_cb.AsFunction(),
        mock_event_update_cb.AsFunction(),
        mock_event_payload_allocate_cb.AsFunction(),
    };
    auto connector_result = runtime.MakeClientConnector(interface, instance, std::move(callbacks));
    SCORE_LANGUAGE_FUTURECPP_ASSERT(connector_result);
    connector = std::move(connector_result.value());
    SCORE_LANGUAGE_FUTURECPP_ASSERT(connector);
}

void ClientConnectorWithCallbacks::ExpectClientConnected(const socom::ServerServiceInterfaceDefinition& configuration)
{
    client_connected_promise = std::promise<void>();
    client_disconnected_promise = std::promise<void>();

    EXPECT_CALL(mock_service_state_change_cb, Call(_, score::socom::ServiceState::kAvailable, configuration))
        .Times(1)
        .WillOnce([this](const auto&, auto, const auto&) {
            client_connected_promise.set_value();
        });

    EXPECT_CALL(mock_service_state_change_cb, Call(_, score::socom::ServiceState::kNotAvailable, configuration))
        // Callback call is racy with IPC message exchange at test teardown
        .Times(AtMost(1))
        .WillOnce([this](const auto&, auto, const auto&) {
            client_disconnected_promise.set_value();
        });
}

void ClientConnectorWithCallbacks::SubscribeEvent(
    socom::EventSubscriptionChangeCallbackMock& mock_event_subscription_change_cb,
    const EventId& event_id)
{
    std::promise<void> event_subscription_change_promise;
    EXPECT_CALL(mock_event_subscription_change_cb, Call(_, event_id, socom::EventState::kSubscribed))
        .WillOnce([&event_subscription_change_promise](auto&, auto, auto) {
            event_subscription_change_promise.set_value();
        });

    // Callback call depends on whether the client or server are destroyed first
    EXPECT_CALL(mock_event_subscription_change_cb, Call(_, event_id, socom::EventState::kUnsubscribed))
        .Times(AtMost(1));

    const auto subscribe_result = connector->SubscribeEvent(event_id, score::socom::EventMode::kUpdate);
    ASSERT_TRUE(subscribe_result);

    EXPECT_EQ(event_subscription_change_promise.get_future().wait_for(kVeryLongTimeout), std::future_status::ready);
}

ServerConnectorWithCallbacks::ServerConnectorWithCallbacks(socom::Runtime& runtime,
                                                           const socom::ServerServiceInterfaceDefinition& configuration,
                                                           const score::socom::ServiceInstance& instance)
{
    CreateConnector(runtime, configuration, instance);
}

void ServerConnectorWithCallbacks::CreateConnector(socom::Runtime& runtime,
                                                   const socom::ServerServiceInterfaceDefinition& interface,
                                                   const score::socom::ServiceInstance& instance)
{
    socom::DisabledServerConnector::Callbacks callbacks{
        mock_method_call_cb.AsFunction(),
        mock_event_subscription_change_cb.AsFunction(),
        mock_event_request_update_cb.AsFunction(),
        mock_method_payload_allocate_cb.AsFunction(),
    };

    auto server_connector_result = runtime.MakeServerConnector(interface, instance, std::move(callbacks));
    SCORE_LANGUAGE_FUTURECPP_ASSERT(server_connector_result);

    connector = score::socom::DisabledServerConnector::Enable(std::move(server_connector_result).value());
    SCORE_LANGUAGE_FUTURECPP_ASSERT(connector);
}

bool WaitOnConnectionState(const GatewayIpcBindingClient& client,
                           const ConnectionState expected_state,
                           const std::chrono::milliseconds timeout)
{
    const auto start = std::chrono::steady_clock::now();
    while (client.IsConnected() != (expected_state == ConnectionState::kConnected))
    {
        if (std::chrono::steady_clock::now() - start > timeout)
        {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

}  // namespace score::gateway_ipc_binding
