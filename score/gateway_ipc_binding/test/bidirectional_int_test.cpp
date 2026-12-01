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

#include "score/gateway_ipc_binding/error.h"
#include "score/gateway_ipc_binding/test/test_constants.h"
#include "score/gateway_ipc_binding/test/test_fixtures.h"
#include "score/gateway_ipc_binding/test/util.h"
#include "score/socom/client_connector.h"
#include "score/socom/error.h"
#include "score/socom/server_connector.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <chrono>
#include <csignal>
#include <cstddef>
#include <future>
#include <memory>
#include <optional>
#include <thread>
#include <vector>

namespace score::gateway_ipc_binding
{
namespace
{

using ::testing::_;
using ::testing::AtMost;
using ::testing::Values;

class ProviderTeardownDeathTest : public GatewayIpcBindingUnconnectedIntegrationTest
{
  protected:
    // The threadsafe death test re-executes this fixture while the parent is still alive.
    // Do not let both processes offer the same mw::com service instance.
    void SetUp() override {}
};

TEST_F(ProviderTeardownDeathTest, ProviderTeardownAbortsWithAnOutstandingEventPayload)
{
#if defined(__QNX__)
    GTEST_SKIP() << "This death test aborts the entire test application on QNX and is therefore excluded.";
#endif

    auto trigger_teardown = [this]() {
        auto gateway_server =
            CreateMwComServer(*runtime_server, "someipd/daemon", MwComServices(mw_com::Role::kProvider, 0U));
        auto gateway_client = CreateMwComClient(
            *runtime_client, "someipd/daemon", MwComServices(mw_com::Role::kConsumer, mw_com_metadata.slot_size));
        ASSERT_NE(gateway_server, nullptr);
        ASSERT_NE(gateway_client, nullptr);
        ASSERT_TRUE(gateway_server->Start());
        ASSERT_TRUE(WaitOnConnectionState(*gateway_client, ConnectionState::kConnected, kVeryLongTimeout));

        ServerConnectorWithCallbacks socom_server{*runtime_server, socom_server_config, instance};
        ClientConnectorWithCallbacks socom_client{*runtime_client, socom_server_config, instance};
        socom_client.SubscribeEvent(socom_server.mock_event_subscription_change_cb, event_id);

        auto payload = socom_server.connector->AllocateEventPayload(event_id);
        ASSERT_TRUE(payload);

        gateway_server.reset();
    };

    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(trigger_teardown(), ::testing::KilledBySignal(SIGABRT), "");
}

TEST_F(GatewayIpcBindingUnconnectedIntegrationTest, Connect)
{
    auto start_result = server->Start();
    ASSERT_TRUE(start_result);
    EXPECT_TRUE(WaitOnConnectionState(*client, ConnectionState::kConnected, kVeryLongTimeout));
}

using GatewayIpcBindingBidirectionalIntegrationTest =
    GatewayIpcBindingBidirectionalTest<GatewayIpcBindingIntegrationTest>;

INSTANTIATE_TEST_SUITE_P(,
                         GatewayIpcBindingBidirectionalIntegrationTest,
                         Values(BidirectionalTestParameter{Direction::kClientToServer},
                                BidirectionalTestParameter{Direction::kServerToClient}),
                         ReadableTestNames);

TEST_P(GatewayIpcBindingBidirectionalIntegrationTest, ClientConnectsToServerWithClientConnector)
{
    ClientConnectorWithCallbacks socom_client;
    socom_client.CreateConnector(GetClientRuntime(), socom_server_config, instance);
    socom_client.ExpectClientConnected(socom_server_config);
    ServerConnectorWithCallbacks socom_server(GetServerRuntime(), socom_server_config, instance);

    EXPECT_EQ(socom_client.client_connected_promise.get_future().wait_for(kVeryLongTimeout), std::future_status::ready);

    socom_server.connector.reset();
    EXPECT_EQ(socom_client.client_disconnected_promise.get_future().wait_for(kVeryLongTimeout),
              std::future_status::ready);
}

class GatewayIpcBindingConnectedBidirectionalIntegrationTest : public GatewayIpcBindingBidirectionalIntegrationTest
{
  protected:
    std::optional<ServerConnectorWithCallbacks> socom_server{};
    std::optional<ClientConnectorWithCallbacks> socom_client{};

    void SetUp() override
    {
        GatewayIpcBindingBidirectionalIntegrationTest::SetUp();
        socom_server.emplace(GetServerRuntime(), socom_server_config, instance);
        socom_client.emplace(GetClientRuntime(), socom_server_config, instance);
    }
};

INSTANTIATE_TEST_SUITE_P(,
                         GatewayIpcBindingConnectedBidirectionalIntegrationTest,
                         Values(BidirectionalTestParameter{Direction::kClientToServer},
                                BidirectionalTestParameter{Direction::kServerToClient}),
                         ReadableTestNames);

TEST_P(GatewayIpcBindingConnectedBidirectionalIntegrationTest, ClientSubscribesToEvent)
{
    std::promise<void> event_subscription_change_promise;
    EXPECT_CALL(socom_server->mock_event_subscription_change_cb, Call(_, event_id, socom::EventState::kSubscribed))
        .WillOnce([&event_subscription_change_promise](auto&, auto, auto) {
            event_subscription_change_promise.set_value();
        });

    const auto subscribe_result = socom_client->connector->SubscribeEvent(event_id, score::socom::EventMode::kUpdate);
    ASSERT_TRUE(subscribe_result);

    EXPECT_EQ(event_subscription_change_promise.get_future().wait_for(kVeryLongTimeout), std::future_status::ready);

    std::promise<void> event_unsubscription_change_promise;
    EXPECT_CALL(socom_server->mock_event_subscription_change_cb, Call(_, event_id, socom::EventState::kUnsubscribed))
        .WillOnce([&event_unsubscription_change_promise](auto&, auto, auto) {
            event_unsubscription_change_promise.set_value();
        });

    const auto unsubscribe_result = socom_client->connector->UnsubscribeEvent(event_id);
    ASSERT_TRUE(unsubscribe_result);

    EXPECT_EQ(event_unsubscription_change_promise.get_future().wait_for(kVeryLongTimeout), std::future_status::ready);
}

TEST_P(GatewayIpcBindingConnectedBidirectionalIntegrationTest, ServerAllocatesEventPayload)
{
    socom_client->SubscribeEvent(socom_server->mock_event_subscription_change_cb, event_id);

    auto payload_handle = socom_server->connector->AllocateEventPayload(event_id);
    ASSERT_TRUE(payload_handle);
    EXPECT_EQ(payload_handle->Data().size(), GetServerMetadata().slot_size);
    EXPECT_NE(payload_handle->Data().data(), nullptr);
    // Test that the allocated slot is released when the payload is destroyed
}

TEST_P(GatewayIpcBindingConnectedBidirectionalIntegrationTest, EventPayloadAllocationWithoutAnySubscriptionFails)
{
    auto payload_handle = socom_server->connector->AllocateEventPayload(event_id);
    EXPECT_EQ(payload_handle, MakeUnexpected(socom::ServerConnectorError::kRuntimeErrorNoClientSubscribedForEvent));
}

TEST_P(GatewayIpcBindingConnectedBidirectionalIntegrationTest, ExhaustedEventPayloadSlotsReturnError)
{
    socom_client->SubscribeEvent(socom_server->mock_event_subscription_change_cb, event_id);

    std::vector<std::optional<socom::WritablePayload>> payload_handles;

    for (std::size_t i = 0U; i < GetServerMetadata().slot_count; ++i)
    {
        auto payload_handle = socom_server->connector->AllocateEventPayload(event_id);
        ASSERT_TRUE(payload_handle);
        payload_handles.push_back(std::move(*payload_handle));
    }

    auto payload_handle = socom_server->connector->AllocateEventPayload(event_id);
    EXPECT_EQ(payload_handle, MakeUnexpected(MwComBindingError::kRuntimeErrorSampleAllocationFailed));

    // Destruction of payload handle should enable allocating again.
    payload_handles.erase(std::begin(payload_handles));
    EXPECT_TRUE(socom_server->connector->AllocateEventPayload(event_id));
}

TEST_P(GatewayIpcBindingConnectedBidirectionalIntegrationTest, ServerSendsEventUpdate)
{
    socom_client->SubscribeEvent(socom_server->mock_event_subscription_change_cb, event_id);

    auto payload_handle = CreatePayload(*socom_server->connector, event_id, kExpectedPayload);

    std::promise<socom::Payload> event_update_received_promise;
    EXPECT_CALL(socom_client->mock_event_update_cb, Call(_, event_id, _))
        .Times(1)
        .WillOnce([&event_update_received_promise](const auto&, auto, auto payload) {
            event_update_received_promise.set_value(std::move(payload));
        });
    auto update_result = socom_server->connector->UpdateEvent(event_id, std::move(payload_handle));
    ASSERT_TRUE(update_result);

    auto payload_future = event_update_received_promise.get_future();
    ASSERT_EQ(payload_future.wait_for(kVeryLongTimeout), std::future_status::ready);

    auto received_payload = payload_future.get();
    EXPECT_EQ(received_payload.Data().size(), GetServerMetadata().slot_size);
    EXPECT_EQ(received_payload.Data()[0], kExpectedPayload[0]);
    EXPECT_EQ(received_payload.Data()[1], kExpectedPayload[1]);
    EXPECT_EQ(received_payload.Data()[2], kExpectedPayload[2]);
    EXPECT_EQ(received_payload.Data()[3], kExpectedPayload[3]);
}

TEST_P(GatewayIpcBindingConnectedBidirectionalIntegrationTest, ServerSendsEventUpdateWithShrunkPayload)
{
    socom_client->SubscribeEvent(socom_server->mock_event_subscription_change_cb, event_id);

    auto payload_handle = CreatePayload(*socom_server->connector, event_id, kExpectedPayload);
    ASSERT_GT(payload_handle.Data().size(), 8U);
    const auto old_size = payload_handle.Data().size();
    const auto new_size = old_size / 2U;
    const auto shrink_success = payload_handle.Shrink(new_size);
    ASSERT_TRUE(shrink_success);

    std::promise<socom::Payload> event_update_received_promise;
    EXPECT_CALL(socom_client->mock_event_update_cb, Call(_, event_id, _))
        .Times(1)
        .WillOnce([&event_update_received_promise](const auto&, auto, auto payload) {
            event_update_received_promise.set_value(std::move(payload));
        });
    auto update_result = socom_server->connector->UpdateEvent(event_id, std::move(payload_handle));
    ASSERT_TRUE(update_result);

    auto payload_future = event_update_received_promise.get_future();
    ASSERT_EQ(payload_future.wait_for(kVeryLongTimeout), std::future_status::ready);

    auto received_payload = payload_future.get();
    EXPECT_EQ(received_payload.Data().size(), new_size);
    ASSERT_GE(received_payload.Data().size(), 4U);  // ensure shrunk payload can still hold expected data
    EXPECT_EQ(received_payload.Data()[0], kExpectedPayload[0]);
    EXPECT_EQ(received_payload.Data()[1], kExpectedPayload[1]);
    EXPECT_EQ(received_payload.Data()[2], kExpectedPayload[2]);
    EXPECT_EQ(received_payload.Data()[3], kExpectedPayload[3]);
}

TEST_P(GatewayIpcBindingConnectedBidirectionalIntegrationTest,
       ClientKeepsEventPayloadsUntilServerReceivesConsumedNotification)
{
    socom_client->SubscribeEvent(socom_server->mock_event_subscription_change_cb, event_id);

    std::vector<socom::Payload> payload_handles;

    for (std::size_t i = 0U; i < GetServerMetadata().slot_count; ++i)
    {
        auto payload_handle = CreatePayload(*socom_server->connector, event_id, kExpectedPayload);
        ASSERT_NE(payload_handle.Data().size(), 0U);
        payload_handle.WritableData()[0] = std::byte{static_cast<std::uint8_t>(i)};  // differentiate payloads

        auto event_update_received_promise = std::make_shared<std::promise<socom::Payload>>();
        EXPECT_CALL(socom_client->mock_event_update_cb, Call(_, event_id, _))
            .Times(1)
            .WillOnce([event_update_received_promise](const auto&, auto, auto payload) {
                event_update_received_promise->set_value(std::move(payload));
            })
            .RetiresOnSaturation();
        auto update_result = socom_server->connector->UpdateEvent(event_id, std::move(payload_handle));
        ASSERT_TRUE(update_result);

        auto payload_future = event_update_received_promise->get_future();
        ASSERT_EQ(payload_future.wait_for(kVeryLongTimeout), std::future_status::ready);

        auto received_payload = payload_future.get();
        EXPECT_EQ(received_payload.Data().size(), GetServerMetadata().slot_size);
        EXPECT_EQ(received_payload.Data()[0], std::byte{static_cast<std::uint8_t>(i)});

        payload_handles.push_back(std::move(received_payload));
    }

    auto payload_handle = socom_server->connector->AllocateEventPayload(event_id);
    EXPECT_EQ(payload_handle, MakeUnexpected(MwComBindingError::kRuntimeErrorSampleAllocationFailed));

    // Destruction of payload handle should enable allocating again.
    payload_handles.erase(std::begin(payload_handles));
    // Need to wait for IPC.
    const auto deadline = std::chrono::steady_clock::now() + kVeryLongTimeout;
    auto reallocated = socom_server->connector->AllocateEventPayload(event_id);
    while ((reallocated == MakeUnexpected(MwComBindingError::kRuntimeErrorSampleAllocationFailed)) &&
           (std::chrono::steady_clock::now() < deadline))
    {
        std::this_thread::sleep_for(std::chrono::milliseconds{10});
        reallocated = socom_server->connector->AllocateEventPayload(event_id);
    }
    EXPECT_TRUE(reallocated.has_value());
}

TEST_P(GatewayIpcBindingConnectedBidirectionalIntegrationTest, ClientDisconnects)
{
    // Use event subscription notification to detect client disconnect.
    socom_client->SubscribeEvent(socom_server->mock_event_subscription_change_cb, event_id);

    std::promise<void> event_unsubscription_change_promise;
    EXPECT_CALL(socom_server->mock_event_subscription_change_cb, Call(_, event_id, socom::EventState::kUnsubscribed))
        .WillOnce([&event_unsubscription_change_promise](auto&, auto, auto) {
            event_unsubscription_change_promise.set_value();
        });

    socom_client->connector.reset();

    EXPECT_EQ(event_unsubscription_change_promise.get_future().wait_for(kVeryLongTimeout), std::future_status::ready);
}

TEST_P(GatewayIpcBindingConnectedBidirectionalIntegrationTest, ClientDisconnectsAndReconnects)
{
    // Use event subscription notification to detect client disconnect.
    socom_client->SubscribeEvent(socom_server->mock_event_subscription_change_cb, event_id);

    std::promise<void> event_unsubscription_change_promise;
    EXPECT_CALL(socom_server->mock_event_subscription_change_cb, Call(_, event_id, socom::EventState::kUnsubscribed))
        .WillOnce([&event_unsubscription_change_promise](auto&, auto, auto) {
            event_unsubscription_change_promise.set_value();
        });

    socom_client->connector.reset();

    EXPECT_EQ(event_unsubscription_change_promise.get_future().wait_for(kVeryLongTimeout), std::future_status::ready);

    // Reconnect to service.
    std::promise<void> client_connected_promise;
    EXPECT_CALL(socom_client->mock_service_state_change_cb,
                Call(_, score::socom::ServiceState::kAvailable, socom_server_config))
        .Times(1)
        .WillOnce([&client_connected_promise](const auto&, auto, const auto&) {
            client_connected_promise.set_value();
        });

    EXPECT_CALL(socom_client->mock_service_state_change_cb,
                Call(_, score::socom::ServiceState::kNotAvailable, socom_server_config))
        // Callback call is racy with IPC message exchange at test teardown.
        .Times(AtMost(1));

    socom_client->CreateConnector(GetClientRuntime(), socom_server_config, instance);

    EXPECT_EQ(client_connected_promise.get_future().wait_for(kVeryLongTimeout), std::future_status::ready);
}

TEST_P(GatewayIpcBindingConnectedBidirectionalIntegrationTest, ServerDisconnects)
{
    socom_server->connector.reset();
    EXPECT_EQ(socom_client->client_disconnected_promise.get_future().wait_for(kVeryLongTimeout),
              std::future_status::ready);
}

TEST_P(GatewayIpcBindingConnectedBidirectionalIntegrationTest, ServerDisconnectsWhileClientIsSubscribed)
{
    // With a live subscription, tearing the offer down cannot fully release the underlying
    // binding: something on the other side still references the subscribed event.
    socom_client->SubscribeEvent(socom_server->mock_event_subscription_change_cb, event_id);

    socom_server->connector.reset();

    EXPECT_EQ(socom_client->client_disconnected_promise.get_future().wait_for(kVeryLongTimeout),
              std::future_status::ready);
}

TEST_P(GatewayIpcBindingConnectedBidirectionalIntegrationTest, ServerDisconnectsAndReconnects)
{
    socom_server->connector.reset();
    EXPECT_EQ(socom_client->client_disconnected_promise.get_future().wait_for(kVeryLongTimeout),
              std::future_status::ready);

    std::promise<void> client_connected_promise;
    EXPECT_CALL(socom_client->mock_service_state_change_cb,
                Call(_, score::socom::ServiceState::kAvailable, socom_server_config))
        .Times(1)
        .WillOnce([&client_connected_promise](const auto&, auto, const auto&) {
            client_connected_promise.set_value();
        });
    EXPECT_CALL(socom_client->mock_service_state_change_cb,
                Call(_, score::socom::ServiceState::kNotAvailable, socom_server_config))
        // Callback call is racy with IPC message exchange at test teardown.
        .Times(AtMost(1));

    socom_server->CreateConnector(GetServerRuntime(), socom_server_config, instance);

    EXPECT_EQ(client_connected_promise.get_future().wait_for(kVeryLongTimeout), std::future_status::ready);
}

}  // namespace
}  // namespace score::gateway_ipc_binding
