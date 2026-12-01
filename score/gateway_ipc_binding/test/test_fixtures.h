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

#ifndef SCORE_GATEWAY_IPC_BINDING_TEST_TEST_FIXTURES_H
#define SCORE_GATEWAY_IPC_BINDING_TEST_TEST_FIXTURES_H

#include "score/gateway_ipc_binding/gateway_ipc_binding_mw_com.h"
#include "score/gateway_ipc_binding/test/test_constants.h"
#include "score/gateway_ipc_binding/test/util.h"
#include "score/socom/callback_mocks.h"
#include "score/socom/runtime.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>

namespace score::gateway_ipc_binding
{

struct BidirectionalTestParameter
{
    Direction direction;
};

class GatewayIpcBindingUnconnectedIntegrationTest : public TestConstants
{
  protected:
    socom::Runtime::Uptr runtime_server = score::socom::CreateRuntime();
    socom::Runtime::Uptr runtime_client = score::socom::CreateRuntime();

    socom::ServiceStateChangeCallbackMock mock_service_state_change_cb{};
    socom::EventUpdateCallbackMock mock_event_update_cb{};
    socom::EventPayloadAllocateCallbackMock mock_event_payload_allocate_cb{};
    socom::MethodCallCallbackMock mock_method_call_cb{};
    socom::EventSubscriptionChangeCallbackMock mock_event_subscription_change_cb{};
    socom::EventRequestUpdateCallbackMock mock_event_request_update_cb{};
    socom::MethodCallPayloadAllocateCallbackMock mock_method_payload_allocate_cb{};

    std::unique_ptr<GatewayIpcBindingServer> server{};
    std::unique_ptr<GatewayIpcBindingClient> client{};

    ~GatewayIpcBindingUnconnectedIntegrationTest() override
    {
        client.reset();
        server.reset();
    }

    mw_com::ServiceConfigs MwComServices(const mw_com::Role role, const std::size_t max_payload_size) const
    {
        return {{
            interface,
            instance,
            "bridged_ipc/bridged",
            6401U,
            1U,
            role,
            {
                {"event_a", mw_com::MwComEventId{1U}, max_payload_size},
                {"event_b", mw_com::MwComEventId{2U}, max_payload_size},
            },
            mw_com_metadata.slot_count,
        }};
    }

    std::unique_ptr<GatewayIpcBindingServer> CreateMwComServer(socom::Runtime& runtime,
                                                               const std::string& someipd_service_specifier,
                                                               mw_com::ServiceConfigs services)
    {
        return mw_com::CreateServer(
            runtime,
            someipd_service_specifier,
            [services = std::move(services)](score::cpp::span<const std::byte>,
                                             const mw_com::AddBridgedServices& add_bridged_services) {
                return add_bridged_services(services);
            });
    }

    std::unique_ptr<GatewayIpcBindingClient> CreateMwComClient(socom::Runtime& runtime,
                                                               const std::string& someipd_service_specifier,
                                                               mw_com::ServiceConfigs services)
    {
        return mw_com::CreateClient(runtime, someipd_service_specifier, std::move(services));
    }

    void CreateMwComPair(const Direction direction, const bool start)
    {
        const bool server_provides = direction == Direction::kClientToServer;
        server = mw_com::CreateServer(*runtime_server,
                                      "someipd/daemon",
                                      [this, server_provides](score::cpp::span<const std::byte>,
                                                              const mw_com::AddBridgedServices& add_bridged_services) {
                                          return add_bridged_services(MwComServices(
                                              server_provides ? mw_com::Role::kProvider : mw_com::Role::kConsumer,
                                              server_provides ? 0U : mw_com_metadata.slot_size));
                                      });
        client = mw_com::CreateClient(*runtime_client,
                                      "someipd/daemon",
                                      MwComServices(server_provides ? mw_com::Role::kConsumer : mw_com::Role::kProvider,
                                                    mw_com_metadata.slot_size));
        ASSERT_NE(server, nullptr);
        ASSERT_NE(client, nullptr);
        if (start)
        {
            ASSERT_NO_FATAL_FAILURE(StartAndWaitForClientConnection());
        }
    }

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(CreateMwComPair(Direction::kClientToServer, false));
    }

    void StartAndWaitForClientConnection()
    {
        auto start_result = server->Start();
        ASSERT_TRUE(start_result);
        EXPECT_TRUE(WaitOnConnectionState(*client, ConnectionState::kConnected, kVeryLongTimeout));
    }
};

class GatewayIpcBindingIntegrationTest : public GatewayIpcBindingUnconnectedIntegrationTest
{
  protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(GatewayIpcBindingUnconnectedIntegrationTest::SetUp());
        ASSERT_NO_FATAL_FAILURE(StartAndWaitForClientConnection());
    }
};

inline std::string ReadableTestNames(const testing::TestParamInfo<BidirectionalTestParameter>& param)
{
    return param.param.direction == Direction::kClientToServer ? "ClientToServer" : "ServerToClient";
}

template <typename Base>
// NOLINTNEXTLINE(fuchsia-multiple-inheritance): GoogleTest parameterized fixture pattern requires WithParamInterface
class GatewayIpcBindingBidirectionalTest : public Base, public ::testing::WithParamInterface<BidirectionalTestParameter>
{
  protected:
    void SetUp() override
    {
        constexpr bool kIsConnectedFixture = std::is_same_v<Base, GatewayIpcBindingIntegrationTest>;
        ASSERT_NO_FATAL_FAILURE(this->CreateMwComPair(this->GetParam().direction, kIsConnectedFixture));
    }

    void TearDown() override
    {
        if (this->GetParam().direction == Direction::kServerToClient)
        {
            this->server.reset();
        }
    }

    socom::Runtime& GetClientRuntime()
    {
        return this->GetParam().direction == Direction::kClientToServer ? *this->runtime_client : *this->runtime_server;
    }

    socom::Runtime& GetServerRuntime()
    {
        return this->GetParam().direction == Direction::kClientToServer ? *this->runtime_server : *this->runtime_client;
    }

    const SharedMemoryMetadata& GetServerMetadata() const
    {
        return this->mw_com_metadata;
    }
};

}  // namespace score::gateway_ipc_binding

#endif  // SCORE_GATEWAY_IPC_BINDING_TEST_TEST_FIXTURES_H
