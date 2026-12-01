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
#include "score/socom/callback_mocks.h"
#include "score/socom/runtime.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <utility>

namespace score::socom
{
namespace
{

using score::utils::string_registry::LiteralTag;
using ::testing::_;

class SmokeRuntimeTest : public ::testing::Test
{
  protected:
    ServerServiceInterfaceDefinition config{ServiceInterfaceIdentifier{"example.interface", LiteralTag{}, {1U, 0U}},
                                            ToNumOfMethods(1U),
                                            ToNumOfEvents(1U)};
    ServiceInstance instance{"instance1", LiteralTag{}};

    Runtime::Uptr runtime = CreateRuntime();

    // ClientConnector mocks
    ServiceStateChangeCallbackMock service_state_change_mock_;
    EventUpdateCallbackMock event_update_mock_;
    EventUpdateCallbackMock requested_event_update_mock_;
    EventPayloadAllocateCallbackMock event_payload_allocate_mock_;

    // ServerConnector mocks
    EventSubscriptionChangeCallbackMock event_subscription_change_mock_;
    EventRequestUpdateCallbackMock event_update_request_mock_;
    MethodCallCallbackMock method_call_mock_;
    MethodCallPayloadAllocateCallbackMock method_payload_allocate_mock_;

    DisabledServerConnector::Callbacks MakeServerCallbacks()
    {
        return DisabledServerConnector::Callbacks{method_call_mock_.AsFunction(),
                                                  event_subscription_change_mock_.AsFunction(),
                                                  event_update_request_mock_.AsFunction(),
                                                  method_payload_allocate_mock_.AsFunction()};
    }

    ClientConnector::Callbacks MakeClientCallbacks()
    {
        return ClientConnector::Callbacks{service_state_change_mock_.AsFunction(),
                                          event_update_mock_.AsFunction(),
                                          requested_event_update_mock_.AsFunction(),
                                          event_payload_allocate_mock_.AsFunction()};
    }
};

class SmokeConnectionTest : public SmokeRuntimeTest
{
  protected:
    void SetUp() override
    {
        SmokeRuntimeTest::SetUp();

        auto client_connector_result = runtime->MakeClientConnector(config, instance, MakeClientCallbacks());
        auto server_connector_result = runtime->MakeServerConnector(config, instance, MakeServerCallbacks());

        ASSERT_TRUE(client_connector_result);
        ASSERT_TRUE(server_connector_result);

        EXPECT_CALL(service_state_change_mock_, Call(_, ServiceState::kAvailable, _)).Times(1);

        client_connector = std::move(client_connector_result.value());
        server_connector = DisabledServerConnector::Enable(std::move(server_connector_result.value()));
    }

    void TearDown() override
    {
        EXPECT_CALL(service_state_change_mock_, Call(_, ServiceState::kNotAvailable, _)).Times(1);
        SmokeRuntimeTest::TearDown();
    }

    std::unique_ptr<ClientConnector> client_connector;
    std::unique_ptr<EnabledServerConnector> server_connector;

    MethodReplyCallbackMock method_reply_mock_;
};

TEST_F(SmokeRuntimeTest, ClientConnectorConstructionWorks)
{
    const auto client_connector_result = runtime->MakeClientConnector(config, instance, MakeClientCallbacks());
    EXPECT_TRUE(client_connector_result);
}

TEST_F(SmokeRuntimeTest, ServerConnectorConstructionWorks)
{
    const auto server_connector_result = runtime->MakeServerConnector(config, instance, MakeServerCallbacks());
    EXPECT_TRUE(server_connector_result);
}

TEST_F(SmokeRuntimeTest, ConnectionSetupWorks)
{
    const auto client_connector_result = runtime->MakeClientConnector(config, instance, MakeClientCallbacks());
    auto server_connector_result = runtime->MakeServerConnector(config, instance, MakeServerCallbacks());

    ASSERT_TRUE(client_connector_result);
    ASSERT_TRUE(server_connector_result);

    EXPECT_CALL(service_state_change_mock_, Call(_, ServiceState::kAvailable, _)).Times(1);

    const auto enabled_server_connector = DisabledServerConnector::Enable(std::move(server_connector_result.value()));

    EXPECT_CALL(service_state_change_mock_, Call(_, ServiceState::kNotAvailable, _)).Times(1);
}

TEST_F(SmokeConnectionTest, ServerSendsEventWhichIsReceivedByTheClient)
{
    EXPECT_CALL(event_update_mock_, Call(_, _, _)).Times(1);
    EXPECT_CALL(event_subscription_change_mock_, Call(_, 0U, EventState::kSubscribed)).Times(1);
    ASSERT_TRUE(client_connector->SubscribeEvent(0U, EventMode::kUpdate));
    EXPECT_TRUE(server_connector->UpdateEvent(0U, EmptyPayload()));
}

TEST_F(SmokeConnectionTest, ClientCallsMethodAndGetsResponse)
{
    MethodCallReplyDataOpt pointer;
    EXPECT_CALL(method_call_mock_, Call(_, 0U, _, _)).WillOnce([&pointer](auto&, auto, auto, auto cb_data) {
        pointer = std::move(cb_data);
        return nullptr;
    });
    const auto invocation = client_connector->CallMethod(
        0U, EmptyPayload(), MethodCallReplyData{method_reply_mock_.AsFunction(), std::nullopt});
    EXPECT_TRUE(invocation.has_value());

    EXPECT_CALL(method_reply_mock_, Call).Times(1);
    ASSERT_TRUE(pointer.has_value());
    pointer->Reply(MethodResult{ApplicationReturn{EmptyPayload()}});
}

}  // namespace
}  // namespace score::socom
