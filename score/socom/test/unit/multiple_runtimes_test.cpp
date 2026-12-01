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
#include "score/socom/clients_t.h"
#include "score/socom/connector_factory.h"
#include "score/socom/payload.h"
#include "score/socom/server_t.h"
#include "score/socom/service_interface_definition.h"
#include "score/socom/vector_payload.h"

#include <gtest/gtest.h>

#include <string_view>

namespace score::socom
{
namespace
{

struct ClientServer
{
    ServerData server;
    ClientData client;

    explicit ClientServer(ConnectorFactory& factory) : server{factory}, client{factory} {}
};

class MultipleRuntimesTest : public ::testing::Test
{
  protected:
    static constexpr std::string_view kTestServiceId{"TestInterface1"};
    static constexpr std::string_view kTestInstanceId{"TestInstance1"};
    ConnectorFactory factory0 = ConnectorFactory{ServiceInterfaceIdentifier{kTestServiceId, {1U, 0U}},
                                                 ToNumOfMethods(2U),
                                                 ToNumOfEvents(3U),
                                                 ServiceInstance{kTestInstanceId}};

    ConnectorFactory factory1 = ConnectorFactory{ServiceInterfaceIdentifier{kTestServiceId, {2U, 3U}},
                                                 ToNumOfMethods(2U),
                                                 ToNumOfEvents(3U),
                                                 ServiceInstance{kTestInstanceId}};

    const Payload real_payload = MakeVectorPayload(MakeVectorBuffer(1U, 2U, 3U, 4U));
    const Payload more_payload =
        MakeVectorPayload(MakeVectorBuffer(1U, 2U, 3U, 4U, 5U, 3U, 2U, 4U, 3U, 2U, 4U, 2U, 4U, 5U, 5U, 3U));
};

TEST_F(MultipleRuntimesTest, StartingTwoServers)
{
    ServerData server0{factory0};
    ServerData server1{factory1};
}

TEST_F(MultipleRuntimesTest, StartingTwoClients)
{
    ClientData client0{factory0, ClientData::NoConnectHelper::kNoConnect};
    ClientData client1{factory1, ClientData::NoConnectHelper::kNoConnect};
}

TEST_F(MultipleRuntimesTest, ConnectingTwoTimesServerAndClient)
{
    ClientServer pair0{factory0};
    ClientServer pair1{factory1};
}

TEST_F(MultipleRuntimesTest, MultipleServerAndClientsAreCreatedAndLastPairExchangesAnEvent)
{
    ClientServer pair0{factory0};
    ClientServer pair1{factory1};

    const auto event = static_cast<EventId>(factory0.GetNumEvents() / 2U);

    pair1.server.ExpectEventSubscription(event);
    const auto sub = pair1.client.CreateEventSubscription(event);

    pair1.client.ExpectEventUpdate(event, real_payload);
    pair1.server.UpdateEvent(event, real_payload);
}

TEST_F(MultipleRuntimesTest, MultipleServerAndClientsAreCreatedAndFirstPairExchangesAnEvent)
{
    ClientServer pair0{factory0};
    ClientServer pair1{factory1};

    constexpr EventId kEvent{1U};

    pair0.server.ExpectEventSubscription(kEvent);
    const auto sub = pair0.client.CreateEventSubscription(kEvent);

    pair0.client.ExpectEventUpdate(kEvent, real_payload);
    pair0.server.UpdateEvent(kEvent, real_payload);
}

TEST_F(MultipleRuntimesTest, MultipleServerAndClientsAreSendingEvents)
{
    ClientServer pair0{factory0};
    ClientServer pair1{factory1};

    const auto event0 = static_cast<EventId>(factory0.GetNumEvents() / 2U);

    pair0.server.ExpectEventSubscription(event0);
    const auto sub0 = pair0.client.CreateEventSubscription(event0);
    pair0.client.ExpectEventUpdate(event0, real_payload);
    pair0.server.UpdateEvent(event0, real_payload);

    constexpr EventId kEvent1{1U};

    pair1.server.ExpectEventSubscription(kEvent1);
    const auto sub1 = pair1.client.CreateEventSubscription(kEvent1);
    pair1.client.ExpectEventUpdate(kEvent1, real_payload);
    pair1.server.UpdateEvent(kEvent1, real_payload);
}

TEST_F(MultipleRuntimesTest, MultipleServerAndClientsAreCreatedAndFirstPairHasAMethodCall)
{
    const auto method0 = static_cast<MethodId>(factory0.GetNumMethods() / 2U);
    const auto result0 = MethodResult{ApplicationReturn{ClonePayload(real_payload)}};

    ClientServer pair0{factory0};
    ClientServer pair1{factory1};

    pair0.server.ExpectAndRespondMethodCalls(1U, method0, real_payload, result0);
    pair0.client.ExpectAndCallMethod(method0, real_payload, result0);
}

TEST_F(MultipleRuntimesTest, MultipleServerAndClientsAreCreatedAndSecondPairHasAMethodCall)
{
    constexpr MethodId kMethod1{1U};
    const auto result1 = MethodResult{ApplicationReturn{ClonePayload(real_payload)}};

    ClientServer pair0{factory0};
    ClientServer pair1{factory1};

    pair1.server.ExpectAndRespondMethodCalls(1U, kMethod1, real_payload, result1);
    pair1.client.ExpectAndCallMethod(kMethod1, real_payload, result1);
}

TEST_F(MultipleRuntimesTest, MultipleServerAndClientsAndBothHaveMethodCalls)
{
    const auto method0 = static_cast<MethodId>(factory0.GetNumMethods() / 2U);
    const auto result0 = MethodResult{ApplicationReturn{ClonePayload(real_payload)}};

    constexpr MethodId kMethod1{1U};
    const auto result1 = MethodResult{ApplicationReturn{ClonePayload(more_payload)}};

    ClientServer pair0{factory0};
    ClientServer pair1{factory1};

    pair0.server.ExpectAndRespondMethodCalls(1U, method0, real_payload, result0);
    pair0.client.ExpectAndCallMethod(method0, real_payload, result0);

    pair1.server.ExpectAndRespondMethodCalls(1U, kMethod1, real_payload, result1);
    pair1.client.ExpectAndCallMethod(kMethod1, real_payload, result1);
}

TEST_F(MultipleRuntimesTest, BothRuntimesHaveSameInstanceIdAndConfigurationButAreStillSeparated)
{
    const auto method0 = static_cast<MethodId>(factory0.GetNumMethods() / 2U);
    const auto result0 = MethodResult{ApplicationReturn{ClonePayload(real_payload)}};
    const auto result1 = MethodResult{ApplicationReturn{ClonePayload(more_payload)}};

    auto rt1 = ConnectorFactory{factory0};
    ClientServer pair0{factory0};
    ClientServer pair1{rt1};

    pair0.server.ExpectAndRespondMethodCalls(1U, method0, real_payload, result0);
    pair0.client.ExpectAndCallMethod(method0, real_payload, result0);

    pair1.server.ExpectAndRespondMethodCalls(1U, method0, real_payload, result1);
    pair1.client.ExpectAndCallMethod(method0, real_payload, result1);
}

}  // namespace
}  // namespace score::socom
