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
#include "score/socom/client_connector.h"
#include "score/socom/clients_t.h"
#include "score/socom/event.h"
#include "score/socom/method.h"
#include "score/socom/payload.h"
#include "score/socom/server_t.h"
#include "score/socom/service_interface_definition.h"
#include "score/socom/single_connection_test_fixture.h"
#include "score/socom/socom_mocks.h"
#include "score/socom/temporary_event_subscription.h"
#include "score/socom/utilities.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace score::socom
{

bool operator==([[maybe_unused]] const ClientConnector& lhs, [[maybe_unused]] const ClientConnector& rhs)
{
    ADD_FAILURE();
    return false;
}

namespace
{

using ::testing::_;
using ::testing::Assign;
using ::testing::ByMove;
using ::testing::DoAll;
using ::testing::Return;
using ::testing::StaticAssertTypeEq;
using ::testing::TestWithParam;
using ::testing::Values;

void Trace(const char* const requirements, const char* const given, const char* const when, const char* const then)
{
    ::testing::Test::RecordProperty("lobster-tracing", requirements);
    ::testing::Test::RecordProperty("given", given);
    ::testing::Test::RecordProperty("when", when);
    ::testing::Test::RecordProperty("then", then);
}

MethodCallReplyDataOpt GetValue(std::future<MethodCallReplyDataOpt> reply_future)
{
    SCOPED_TRACE("GetValue");
    EXPECT_TRUE(reply_future.valid());
    reply_future.wait();
    return reply_future.get();
}

#ifdef WITH_SOCOM_DEADLOCK_DETECTION

ClientConnector::Uptr CreateConnectedClientWithEventSubscription(ConnectorFactory& connector_factory,
                                                                 ServerData& server,
                                                                 ClientConnectorCallbacksMock& cc_callbacks,
                                                                 const EventId event_id)
{
    std::atomic<bool> available{false};

    EXPECT_CALL(cc_callbacks, OnServiceStateChange(_, ServiceState::kAvailable, _)).WillOnce(Assign(&available, true));
    auto client0 = connector_factory.CreateClientConnector(cc_callbacks);
    WaitForAtomics(available);

    const auto& subscribed = server.ExpectOnEventSubscriptionChange(event_id, EventState::kSubscribed);
    EXPECT_TRUE(client0->SubscribeEvent(event_id, EventMode::kUpdate));
    WaitForAtomics(subscribed);

    return client0;
}

std::function<void(const ClientConnector&, ServiceState, ServiceInterfaceDefinition)> DeleteClientStateChange(
    std::unique_ptr<ClientConnector>& client0)
{
    return [&client0](const auto& /*client_connector*/, auto /*state*/, const auto& /*configuration*/) {
        client0.reset();
    };
}

std::function<void(const ClientConnector&, EventId, const Payload&)> DeleteClient(
    std::unique_ptr<ClientConnector>& client0)
{
    return [&client0](const ClientConnector& /*cc*/, const EventId /*eid*/, const Payload& /*pl*/) {
        client0.reset();
    };
}

#endif

namespace test_values
{

template <typename T>
struct TestMemberPair
{
    const T client_id;
    const T server_id;
};

using TestMethodId = TestMemberPair<MethodId>;
using TestEventId = TestMemberPair<EventId>;
using TestMethodIds = std::vector<TestMethodId>;
using TestEventIds = std::vector<TestEventId>;

struct TestSetup
{
    explicit TestSetup(ServiceInterfaceDefinition service_interface_configuration_in,
                       TestMethodIds test_method_ids_in = {},
                       TestEventIds test_event_ids_in = {})
        : service_interface_configuration{std::move(service_interface_configuration_in)},
          test_method_ids{std::move(test_method_ids_in)},
          test_event_ids{std::move(test_event_ids_in)}
    {
    }

    const ServiceInterfaceDefinition service_interface_configuration;
    const TestMethodIds test_method_ids;
    const TestEventIds test_event_ids;
};

std::ostream& operator<<(std::ostream& out, const TestSetup& /*ignored*/)
{
    return out;
}

const Payload& RealPayload()
{
    static const Payload kPayload = MakeVectorPayload(MakeVectorBuffer(1U, 2U, 3U, 4U));
    return kPayload;
}

const MethodResult& DefaultApplicationReturn()
{
    static const MethodResult kResult{ApplicationReturn{}};
    return kResult;
}

ServiceInterfaceIdentifier MakeServiceInterface()
{
    return ServiceInterfaceIdentifier{std::string_view{"TestInterface1"}, ServiceInterfaceIdentifier::Version{1U, 2U}};
}

ServiceInstance MakeServiceInstance()
{
    return ServiceInstance{std::string_view{"TestInstance1"}};
}

ServerServiceInterfaceDefinition MakeServerConfiguration()
{
    return ServerServiceInterfaceDefinition{MakeServiceInterface(), ToNumOfMethods(2U), ToNumOfEvents(3U)};
}

auto MakeSetups()
{
    const auto service_interface = MakeServiceInterface();
    const auto server_configuration = MakeServerConfiguration();

    const TestSetup full_client_configuration_setup{
        server_configuration, {{0U, 0U}, {1U, 1U}}, {{0U, 0U}, {1U, 1U}, {2U, 2U}}};

    const ServiceInterfaceDefinition no_client_configuration{service_interface};
    const TestSetup no_client_configuration_setup{
        no_client_configuration, {{0U, 0U}, {1U, 1U}}, {{0U, 0U}, {1U, 1U}, {2U, 2U}}};

    const ServerServiceInterfaceDefinition method_without_event_configuration{
        service_interface, ToNumOfMethods(2U), ToNumOfEvents(0U)};
    const TestSetup method_without_event_configuration_setup{
        method_without_event_configuration, {{0U, 0U}, {1U, 1U}}, {}};

    const ServiceInterfaceDefinition method_subset_client_configuration{
        service_interface, ToNumOfMethods(1U), ToNumOfEvents(3U)};
    const TestSetup method_subset_client_configuration_setup{
        method_subset_client_configuration, {{0U, 0U}}, {{0U, 0U}, {1U, 1U}, {2U, 2U}}};

    const ServerServiceInterfaceDefinition event_without_method_configuration{
        service_interface, ToNumOfMethods(0U), ToNumOfEvents(3U)};
    const TestSetup event_without_method_configuration_setup{
        event_without_method_configuration, {}, {{0U, 0U}, {1U, 1U}, {2U, 2U}}};

    const ServiceInterfaceDefinition event_subset_client_configuration{
        service_interface, ToNumOfMethods(2U), ToNumOfEvents(2U)};
    const TestSetup event_subset_client_configuration_setup{
        event_subset_client_configuration, {{0U, 0U}, {1U, 1U}}, {{0U, 0U}, {1U, 1U}}};

    return Values(full_client_configuration_setup,
                  no_client_configuration_setup,
                  method_without_event_configuration_setup,
                  method_subset_client_configuration_setup,
                  event_without_method_configuration_setup,
                  event_subset_client_configuration_setup);
}

}  // namespace test_values

class ConstructionClientConnectorTest : public ::testing::TestWithParam<test_values::TestSetup>
{
  protected:
    ServiceStateChangeCallbackMock state_change_mock;
    EventUpdateCallbackMock event_update_mock;
    EventPayloadAllocateCallbackMock event_payload_allocate_mock;

    const score::Result<ClientConnector::Uptr> callback_missing =
        score::MakeUnexpected(ConstructionError::kCallbackMissing);

    ConnectorFactory connector_factory =
        ConnectorFactory{test_values::MakeServerConfiguration(), test_values::MakeServiceInstance()};

    ClientConnectorCallbacksMock callbacks;
};

TEST_P(ConstructionClientConnectorTest, ConstructCallbackMissing)
{
    std::vector<ClientConnector::Callbacks> input;
    input.emplace_back(ClientConnector::Callbacks{
        nullptr,
        event_update_mock.AsFunction(),
        event_update_mock.AsFunction(),
        event_payload_allocate_mock.AsFunction(),
    });
    input.emplace_back(ClientConnector::Callbacks{
        state_change_mock.AsFunction(),
        nullptr,
        event_update_mock.AsFunction(),
        event_payload_allocate_mock.AsFunction(),
    });
    input.emplace_back(ClientConnector::Callbacks{
        state_change_mock.AsFunction(),
        event_update_mock.AsFunction(),
        nullptr,
        event_payload_allocate_mock.AsFunction(),
    });
    input.emplace_back(ClientConnector::Callbacks{
        state_change_mock.AsFunction(),
        event_update_mock.AsFunction(),
        event_update_mock.AsFunction(),
        nullptr,
    });

    for (auto& cb : input)
    {
        auto cc = connector_factory.CreateClientConnectorWithResult(
            GetParam().service_interface_configuration, test_values::MakeServiceInstance(), std::move(cb));

        StaticAssertTypeEq<decltype(cc), score::Result<ClientConnector::Uptr>>();
        EXPECT_EQ(cc, callback_missing);
    }
}

INSTANTIATE_TEST_SUITE_P(ConstructionClientConnectorTestInstance,
                         ConstructionClientConnectorTest,
                         test_values::MakeSetups());

class UnconnectedClientConnectorTest : public ::testing::TestWithParam<test_values::TestSetup>
{
  protected:
    ConnectorFactory connector_factory =
        ConnectorFactory{test_values::MakeServerConfiguration(), test_values::MakeServiceInstance()};

    ClientConnectorCallbacksMock callbacks;
    ClientConnector::Uptr cc{connector_factory.CreateClientConnector(GetParam().service_interface_configuration,
                                                                     test_values::MakeServiceInstance(),
                                                                     callbacks)};

    const score::Result<void> service_not_available = score::MakeUnexpected(Error::kRuntimeErrorServiceNotAvailable);
};

TEST_P(UnconnectedClientConnectorTest, CreationOfSecondClientConnectorReturnsDuplicateError)
{
    auto second_cc = connector_factory.CreateClientConnectorWithResult(GetParam().service_interface_configuration,
                                                                       test_values::MakeServiceInstance(),
                                                                       CreateClientCallbacks(callbacks));
    EXPECT_EQ(second_cc.error(), ConstructionError::kDuplicateClient);

    cc.reset();
    second_cc = connector_factory.CreateClientConnectorWithResult(GetParam().service_interface_configuration,
                                                                  test_values::MakeServiceInstance(),
                                                                  CreateClientCallbacks(callbacks));
    EXPECT_TRUE(second_cc);
}

TEST_P(UnconnectedClientConnectorTest, SubscribeEventReturnsServiceNotAvailable)
{
    for (const auto& input : GetParam().test_event_ids)
    {
        EXPECT_EQ(service_not_available, cc->SubscribeEvent(input.client_id, EventMode::kUpdate));
    }
}

TEST_P(UnconnectedClientConnectorTest, UnsubscribeEventReturnsServiceNotAvailable)
{
    for (const auto& input : GetParam().test_event_ids)
    {
        EXPECT_EQ(service_not_available, cc->UnsubscribeEvent(input.client_id));
    }
}

TEST_P(UnconnectedClientConnectorTest, UnsubscribeEventIgnoreSubscribedEventReturnsServiceNotAvailable)
{
    for (const auto& input : GetParam().test_event_ids)
    {
        EXPECT_EQ(service_not_available, cc->SubscribeEvent(input.client_id, EventMode::kUpdate));
        EXPECT_EQ(service_not_available, cc->UnsubscribeEvent(input.client_id));
    }
}

TEST_P(UnconnectedClientConnectorTest, RequestEventUpdateIgnoreSubscribedEventReturnsServiceNotAvailable)
{
    for (const auto& input : GetParam().test_event_ids)
    {
        EXPECT_EQ(service_not_available, cc->SubscribeEvent(input.client_id, EventMode::kUpdate));
        EXPECT_EQ(service_not_available, cc->RequestEventUpdate(input.client_id));
    }
}

TEST_P(UnconnectedClientConnectorTest, CallMethodReturnsServiceNotAvailable)
{
    MethodReplyCallbackMock mrcb;
    const auto no_connection_method = score::MakeUnexpected(Error::kRuntimeErrorServiceNotAvailable);

    for (const auto& input : GetParam().test_method_ids)
    {
        const auto result =
            cc->CallMethod(input.client_id, EmptyPayload(), MethodCallReplyData{mrcb.AsFunction(), std::nullopt});

        EXPECT_EQ(result, no_connection_method);
    }
}

INSTANTIATE_TEST_SUITE_P(UnconnectedClientConnectorTestInstance,
                         UnconnectedClientConnectorTest,
                         test_values::MakeSetups());

class UnavailableServerConnectorClientConnectorTest : public TestWithParam<test_values::TestSetup>
{
  protected:
    ConnectorFactory connector_factory{test_values::MakeServerConfiguration(), test_values::MakeServiceInstance()};

    ServerConnectorCallbacksMock server_callbacks;
    DisabledServerConnector::Uptr server{connector_factory.CreateServerConnector(server_callbacks)};

    ClientConnectorCallbacksMock callbacks;
    ClientConnector::Uptr cc{connector_factory.CreateClientConnector(GetParam().service_interface_configuration,
                                                                     test_values::MakeServiceInstance(),
                                                                     callbacks)};

    const score::Result<void> service_not_available = score::MakeUnexpected(Error::kRuntimeErrorServiceNotAvailable);

    const EventState subscribed{EventState::kSubscribed};
};

TEST_P(UnavailableServerConnectorClientConnectorTest, SubscribeEventReturnsServiceNotAvailable)
{
    for (const auto& input : GetParam().test_event_ids)
    {
        EXPECT_EQ(service_not_available, cc->SubscribeEvent(input.client_id, EventMode::kUpdate));
    }
}

TEST_P(UnavailableServerConnectorClientConnectorTest, UnsubscribeEventReturnsServiceNotAvailable)
{
    for (const auto& input : GetParam().test_event_ids)
    {
        EXPECT_EQ(service_not_available, cc->UnsubscribeEvent(input.client_id));
    }
}

TEST_P(UnavailableServerConnectorClientConnectorTest, UnsubscribeEventIgnoreSubscribedEventReturnsServiceNotAvailable)
{
    for (const auto& input : GetParam().test_event_ids)
    {
        EXPECT_EQ(service_not_available, cc->SubscribeEvent(input.client_id, EventMode::kUpdate));
        EXPECT_EQ(service_not_available, cc->UnsubscribeEvent(input.client_id));
    }
}

TEST_P(UnavailableServerConnectorClientConnectorTest, RequestEventUpdateIgnoreSubscribedEventReturnsServiceNotAvailable)
{
    for (const auto& input : GetParam().test_event_ids)
    {
        EXPECT_EQ(service_not_available, cc->SubscribeEvent(input.client_id, EventMode::kUpdate));
        EXPECT_EQ(service_not_available, cc->RequestEventUpdate(input.client_id));
    }
}

TEST_P(UnavailableServerConnectorClientConnectorTest, CallMethodReturnsServiceNotAvailable)
{
    MethodReplyCallbackMock mrcb;
    const auto no_connection_method = score::MakeUnexpected(Error::kRuntimeErrorServiceNotAvailable);

    for (const auto& input : GetParam().test_method_ids)
    {
        const auto result =
            cc->CallMethod(input.client_id, EmptyPayload(), MethodCallReplyData{mrcb.AsFunction(), std::nullopt});

        EXPECT_EQ(result, no_connection_method);
    }
}

INSTANTIATE_TEST_SUITE_P(UnavailableServerConnectorClientConnectorTestInstance,
                         UnavailableServerConnectorClientConnectorTest,
                         test_values::MakeSetups());

class ConnectedClientConnectorTest : public ::testing::TestWithParam<test_values::TestSetup>
{
  protected:
    ConnectorFactory connector_factory{test_values::MakeServerConfiguration(), test_values::MakeServiceInstance()};

    ServerData server{connector_factory};

    std::unique_ptr<ClientData> client_owner{std::make_unique<ClientData>(connector_factory,
                                                                          GetParam().service_interface_configuration,
                                                                          test_values::MakeServiceInstance())};

    ClientData& client = *client_owner;

    MethodReplyCallbackMock reply_mock{};

    const EventState subscribed{EventState::kSubscribed};

    std::unique_ptr<TemporaryEventSubscription> CreateEventSubscription(
        test_values::TestEventIds::const_reference input)
    {
        const auto& wait_subscription =
            server.ExpectOnEventSubscriptionChange(input.server_id, EventState::kSubscribed);
        auto subscription = client.CreateEventSubscription(input.client_id);
        WaitForAtomics(wait_subscription);

        return subscription;
    }

    void UnsubscribeEventSync(std::unique_ptr<TemporaryEventSubscription> subscription,
                              test_values::TestEventIds::const_reference input)
    {
        const auto& wait_unsubscribed =
            server.ExpectOnEventSubscriptionChange(input.server_id, EventState::kUnsubscribed);
        subscription = nullptr;
        WaitForAtomics(wait_unsubscribed);
    }
};

TEST_P(ConnectedClientConnectorTest, CallMethodWithoutReply)
{
    for (const auto& input : GetParam().test_method_ids)
    {
        auto reply_future = server.ExpectAndReturnMethodCall(input.server_id, test_values::RealPayload());

        client.CallMethodFireAndForget(input.client_id, test_values::RealPayload());

        const auto reply_callback = GetValue(std::move(reply_future));
        EXPECT_EQ(reply_callback, std::nullopt);
    }
}

TEST_P(ConnectedClientConnectorTest, CallMethodWithReply)
{
    for (const auto& input : GetParam().test_method_ids)
    {
        auto reply_future = server.ExpectAndReturnMethodCall(input.server_id, test_values::RealPayload());

        const auto& wait_reply = client.ExpectAndCallMethod(
            input.client_id, test_values::RealPayload(), test_values::DefaultApplicationReturn());

        auto reply_callback = GetValue(std::move(reply_future));
        ASSERT_NE(reply_callback, std::nullopt);

        reply_callback->Reply(test_values::DefaultApplicationReturn());
        WaitForAtomics(wait_reply);
    }
}

TEST_P(ConnectedClientConnectorTest, DestroyClientConnectorPendingMethod)
{
    if (GetParam().test_method_ids.empty())
    {
        return;
    }

    const auto& input = GetParam().test_method_ids.at(0U);

    auto reply_callback_future = server.ExpectAndReturnMethodCall(input.server_id, EmptyPayload());

    client.CallMethod(input.client_id, EmptyPayload(), reply_mock.AsFunction());

    auto reply_callback = GetValue(std::move(reply_callback_future));

    client_owner = nullptr;

    reply_callback->Reply(test_values::DefaultApplicationReturn());
}

TEST_P(ConnectedClientConnectorTest, SubscribeEvent)
{
    for (const auto& input : GetParam().test_event_ids)
    {
        const auto& wait_subscribed = server.ExpectOnEventSubscriptionChange(input.server_id, EventState::kSubscribed);

        auto subscription = client.CreateEventSubscription(input.client_id);
        WaitForAtomics(wait_subscribed);

        UnsubscribeEventSync(std::move(subscription), input);
    }
}

TEST_P(ConnectedClientConnectorTest, ClientWithEventSubscriptionUnsubscribes)
{
    for (const auto& input : GetParam().test_event_ids)
    {
        const auto& wait_subscribed = server.ExpectOnEventSubscriptionChange(input.server_id, EventState::kSubscribed);

        {
            auto subscription = client.CreateEventSubscription(input.client_id);
            WaitForAtomics(wait_subscribed);
            UnsubscribeEventSync(std::move(subscription), input);
        }

        server.UpdateEvent(input.server_id, test_values::RealPayload());
    }
}

TEST_P(ConnectedClientConnectorTest, UnsubscribeEvent)
{
    for (const auto& input : GetParam().test_event_ids)
    {
        auto subscription = CreateEventSubscription(input);

        const auto& wait_unsubscribed =
            server.ExpectOnEventSubscriptionChange(input.server_id, EventState::kUnsubscribed);

        subscription = nullptr;
        WaitForAtomics(wait_unsubscribed);
    }
}

TEST_P(ConnectedClientConnectorTest, RequestEventUpdate)
{
    for (const auto& input : GetParam().test_event_ids)
    {
        auto subscription = CreateEventSubscription(input);

        const auto& wait_update_request = server.ExpectUpdateEventRequest(input.server_id);

        client.RequestEventUpdate(input.client_id);
        WaitForAtomics(wait_update_request);

        UnsubscribeEventSync(std::move(subscription), input);
    }
}

TEST_P(ConnectedClientConnectorTest, OnEventUpdate)
{
    for (const auto& input : GetParam().test_event_ids)
    {
        server.UpdateEvent(input.server_id, test_values::RealPayload());

        auto subscription = CreateEventSubscription(input);

        const auto& wait_event_update = client.ExpectEventUpdate(input.client_id, test_values::RealPayload());

        server.UpdateEvent(input.server_id, test_values::RealPayload());
        WaitForAtomics(wait_event_update);

        UnsubscribeEventSync(std::move(subscription), input);

        server.UpdateEvent(input.server_id, test_values::RealPayload());
    }
}

TEST_P(ConnectedClientConnectorTest, OnRequestedEventUpdate)
{
    for (const auto& input : GetParam().test_event_ids)
    {
        server.UpdateEvent(input.server_id, test_values::RealPayload());

        auto subscription = CreateEventSubscription(input);

        const auto& wait_request_update = server.ExpectUpdateEventRequest(input.server_id);
        client.RequestEventUpdate(input.client_id);
        WaitForAtomics(wait_request_update);

        const auto& wait_event_update = client.ExpectRequestedEventUpdate(input.client_id, test_values::RealPayload());

        server.UpdateRequestedEvent(input.server_id, test_values::RealPayload());
        WaitForAtomics(wait_event_update);

        UnsubscribeEventSync(std::move(subscription), input);

        server.UpdateEvent(input.server_id, test_values::RealPayload());
    }
}

INSTANTIATE_TEST_SUITE_P(ConnectedClientConnectorTestInstance, ConnectedClientConnectorTest, test_values::MakeSetups());

class ClientConnectorTest : public SingleConnectionTest
{
  protected:
    const score::Result<void> not_available = score::MakeUnexpected(Error::kRuntimeErrorServiceNotAvailable);
};

TEST_F(ClientConnectorTest, ConfigurationAndInstanceIsAsExpected)
{
    ClientConnectorCallbacksMock callbacks;
    ClientConnector::Uptr cc{connector_factory.CreateClientConnector(callbacks)};

    auto validate_configuration = [this](const ClientConnector& connector) {
        const auto& service_cfg = connector.GetConfiguration();
        EXPECT_EQ(service_cfg.interface, service_interface);
        EXPECT_EQ(service_cfg.num_methods, num_methods);
        EXPECT_EQ(service_cfg.num_events, num_events);
    };

    auto validate_service_instance = [this](const ClientConnector& connector) {
        EXPECT_EQ(connector.GetServiceInstance(), service_instance);
    };

    EXPECT_CALL(callbacks, OnServiceStateChange(_, ServiceState::kAvailable, _))
        .WillOnce([&validate_configuration, &validate_service_instance](
                      const ClientConnector& connector, auto /*state*/, const auto& /*cfg*/) {
            validate_configuration(connector);
            validate_service_instance(connector);
        });
    EXPECT_CALL(callbacks, OnServiceStateChange(_, ServiceState::kNotAvailable, _));
    ServerData server{connector_factory};
}

TEST_F(ClientConnectorTest, ServiceStateIsRetrievable)
{
    ClientConnectorCallbacksMock callbacks;
    ClientConnector::Uptr cc{connector_factory.CreateClientConnector(callbacks)};

    EXPECT_CALL(callbacks, OnServiceStateChange(_, ServiceState::kAvailable, _))
        .WillOnce([](const ClientConnector& connector, auto /*state*/, const auto& /*cfg*/) {
            EXPECT_EQ(connector.IsServiceAvailable(), true);
        });
    EXPECT_CALL(callbacks, OnServiceStateChange(_, ServiceState::kNotAvailable, _))
        .WillOnce([](const ClientConnector& connector, auto /*state*/, const auto& /*cfg*/) {
            EXPECT_EQ(connector.IsServiceAvailable(), false);
        });
    ServerData server{connector_factory};
}

TEST_F(ClientConnectorTest, RetrieveServerConnectorConfig)
{
    ClientData client0{connector_factory, ClientData::NoConnectHelper::kNoConnect};

    const auto& available =
        client0.ExpectServiceStateChange(1U, ServiceState::kAvailable, connector_factory.GetConfiguration());

    ServerData server{connector_factory};
    WaitForAtomics(available);

    client0.ExpectServiceStateChange(ServiceState::kNotAvailable);
}

TEST_F(ClientConnectorTest, DifferentServiceInterfaceId)
{
    Trace("Socom.CR_Socom_IdentityAndVersion",
          "an enabled server connector with a different service interface identifier",
          "a client connector is created for the default service interface identifier",
          "the client connector does not become available");

    auto modified_interface_id =
        std::string{connector_factory.GetConfiguration().GetInterface().id.StringView()} + std::to_string(1);
    const auto conf = ServerServiceInterfaceDefinition{
        ServiceInterfaceIdentifier{std::move(modified_interface_id),
                                   connector_factory.GetConfiguration().GetInterface().version},
        ToNumOfMethods(connector_factory.GetNumMethods()),
        ToNumOfEvents(connector_factory.GetNumEvents())};
    ServerData server{connector_factory, conf, connector_factory.GetInstance()};

    ClientData sanity_client{connector_factory, conf, connector_factory.GetInstance()};

    ClientData client{connector_factory, ClientData::NoConnectHelper::kNoConnect};
}

TEST_F(ClientConnectorTest, DifferentServiceInstanceId)
{
    Trace("Socom.CR_Socom_IdentityAndVersion",
          "an enabled server connector with a different service instance identifier",
          "a client connector is created for the default service instance",
          "the client connector does not become available");

    const auto modified_instance_id =
        ServiceInstance{std::string{connector_factory.GetInstance().id.StringView()} + std::to_string(1)};
    ServerData server{connector_factory, connector_factory.GetConfiguration(), modified_instance_id};

    ClientData sanity_client{connector_factory, connector_factory.GetConfiguration(), modified_instance_id};

    ClientData client{connector_factory, ClientData::NoConnectHelper::kNoConnect};
}

TEST_F(ClientConnectorTest, DifferentServiceInterfaceMajorVersion)
{
    Trace("Socom.CR_Socom_IdentityAndVersion",
          "an enabled server connector whose interface major version differs from the client major version",
          "a client connector is created for the default interface version",
          "the client connector does not become available");

    const auto modified_major_interface = ServiceInterfaceIdentifier{
        connector_factory.GetConfiguration().GetInterface().id,
        {static_cast<std::uint16_t>(connector_factory.GetConfiguration().GetInterface().version.major + 1U),
         connector_factory.GetConfiguration().GetInterface().version.minor}};
    const auto conf = ServerServiceInterfaceDefinition{modified_major_interface,
                                                       ToNumOfMethods(connector_factory.GetNumMethods()),
                                                       ToNumOfEvents(connector_factory.GetNumEvents())};
    ServerData server{connector_factory, conf, connector_factory.GetInstance()};

    {
        ClientData sanity_client{connector_factory, conf, connector_factory.GetInstance()};
    }
    ClientData client{connector_factory, ClientData::NoConnectHelper::kNoConnect};
}

TEST_F(ClientConnectorTest, BiggerServiceInterfaceMinorVersion)
{
    Trace("Socom.CR_Socom_IdentityAndVersion",
          "an enabled server connector with a lower minor version than the client",
          "a client connector is created with the higher minor version",
          "the client connector does not become available");

    const auto modified_minor_interface = ServiceInterfaceIdentifier{
        connector_factory.GetConfiguration().GetInterface().id,
        {connector_factory.GetConfiguration().GetInterface().version.major,
         static_cast<std::uint16_t>(connector_factory.GetConfiguration().GetInterface().version.minor - 1U)}};

    const auto conf = ServerServiceInterfaceDefinition{modified_minor_interface,
                                                       ToNumOfMethods(connector_factory.GetNumMethods()),
                                                       ToNumOfEvents(connector_factory.GetNumEvents())};
    ServerData server{connector_factory, conf, connector_factory.GetInstance()};

    {
        ClientData sanity_client{connector_factory, conf, connector_factory.GetInstance()};
    }
    ClientData client1{connector_factory, ClientData::NoConnectHelper::kNoConnect};
}

TEST_F(ClientConnectorTest, SmallerServiceInterfaceMinorVersion)
{
    Trace("Socom.CR_Socom_IdentityAndVersion",
          "an enabled server connector with a higher minor version and matching major version",
          "a client connector is created with a smaller compatible minor version",
          "the client connector connects and becomes available");

    const auto modified_minor_interface = ServiceInterfaceIdentifier{
        connector_factory.GetConfiguration().GetInterface().id,
        {connector_factory.GetConfiguration().GetInterface().version.major,
         static_cast<std::uint16_t>(connector_factory.GetConfiguration().GetInterface().version.minor + 1U)}};

    const auto conf = ServerServiceInterfaceDefinition{modified_minor_interface,
                                                       ToNumOfMethods(connector_factory.GetNumMethods()),
                                                       ToNumOfEvents(connector_factory.GetNumEvents())};
    ServerData server{connector_factory, conf, connector_factory.GetInstance()};

    ClientData client1{connector_factory};
}

TEST_F(ClientConnectorTest, OnStateChangeDoMethodCall)
{
    std::atomic<bool> available{false};
    std::atomic<bool> method_call{false};

    ClientData client0{connector_factory,
                       ClientData::NoConnectHelper::kMightConnect,
                       [this, &available](const auto& client_connector, auto state, const auto& configuration) {
                           EXPECT_EQ(state, ServiceState::kAvailable);
                           EXPECT_EQ(configuration, connector_factory.GetConfiguration());

                           const auto handle = client_connector.CallMethod(kMethodId, EmptyPayload(), std::nullopt);
                           EXPECT_TRUE(handle);
                           available = true;
                       }};

    ServerConnectorCallbacksMock server_callbacks;

    EXPECT_CALL(server_callbacks, OnMethodCall(_, kMethodId, PayloadEq(EmptyPayload()), _))
        .WillOnce(DoAll(Assign(&method_call, true), Return(ByMove(std::make_unique<MethodInvocation>()))));

    auto server_connector = connector_factory.CreateAndEnable(server_callbacks);
    WaitForAtomics(available, method_call);

    client0.ExpectServiceStateChange(ServiceState::kNotAvailable);
}

TEST_F(ClientConnectorTest, OnStateChangeRequestEventUpdate)
{
    std::atomic<bool> available{false};
    std::atomic<bool> event_update_request{false};

    ClientData client0{connector_factory,
                       ClientData::NoConnectHelper::kMightConnect,
                       [this, &available](const auto& client_connector, auto state, const auto& configuration) {
                           EXPECT_EQ(state, ServiceState::kAvailable);
                           EXPECT_EQ(configuration, connector_factory.GetConfiguration());

                           available = true;

                           EXPECT_TRUE(client_connector.RequestEventUpdate(kEventId));
                       }};

    ServerConnectorCallbacksMock server_callbacks;

    EXPECT_CALL(server_callbacks, OnEventUpdateRequest(_, kEventId)).WillOnce(Assign(&event_update_request, true));

    auto server_connector = connector_factory.CreateAndEnable(server_callbacks);
    WaitForAtomics(available, event_update_request);

    client0.ExpectServiceStateChange(ServiceState::kNotAvailable);
}

using ClientConnectorStartingConnectionDeathTest = ClientConnectorTest;

#ifdef WITH_SOCOM_DEADLOCK_DETECTION

TEST_F(ClientConnectorStartingConnectionDeathTest, ClientDeletionByOnStateChangeResultsInLoggingAndTermination)
{
    auto el_failure = [this]() {
        ClientConnector::Uptr client0;

        ClientConnectorCallbacksMock cc_callbacks;
        EXPECT_CALL(cc_callbacks, OnServiceStateChange(_, ServiceState::kAvailable, _))
            .WillOnce(DeleteClientStateChange(client0));

        client0 = connector_factory.CreateClientConnector(cc_callbacks);
        ServerData server{connector_factory};
    };
    const std::string expected_message{"SOCom error: A callback causes the ClientConnector"};
    EXPECT_DEATH(el_failure(), expected_message);
}

class ClientConnectorDeathTest : public ClientConnectorTest
{
  protected:
    ClientConnectorCallbacksMock cc_callbacks;
    ServerData server{connector_factory};
    std::unique_ptr<ClientConnector> client0 =
        CreateConnectedClientWithEventSubscription(connector_factory, server, cc_callbacks, kEventId);
    const std::string expected_message{"SOCom error: A callback causes the ClientConnector"};

    ClientConnectorDeathTest()
    {
        server.ExpectOnEventSubscriptionChange(kEventId, EventState::kUnsubscribed);
    }
};

using ClientConnectorUnsubscribeTest = ClientConnectorDeathTest;

TEST_F(ClientConnectorUnsubscribeTest, ClientUnsubscribesInEventCallbackSuccessfully)
{
    EXPECT_CALL(cc_callbacks, OnEventUpdate(_, _, _)).WillOnce([this]() {
        EXPECT_TRUE(client0->UnsubscribeEvent(kEventId));
    });

    server.UpdateEvent(kEventId, EmptyPayload());
}

TEST_F(ClientConnectorDeathTest, ClientDeletionByOnStateChangeResultsInLoggingAndTermination)
{
    const auto el_failure = [this]() {
        EXPECT_CALL(cc_callbacks, OnServiceStateChange(_, ServiceState::kNotAvailable, _))
            .WillOnce(DeleteClientStateChange(client0));

        auto dsc = server.Disable();
    };
    EXPECT_DEATH(el_failure(), expected_message);
}

TEST_F(ClientConnectorDeathTest, ClientDeletionByOnEventUpdateResultsInLoggingAndTermination)
{
    const auto el_failure = [this]() {
        EXPECT_CALL(cc_callbacks, OnEventUpdate(_, _, _)).WillOnce(DeleteClient(client0));

        server.UpdateEvent(kEventId, EmptyPayload());
    };
    EXPECT_DEATH(el_failure(), expected_message);
}

TEST_F(ClientConnectorDeathTest, ClientDeletionByOnRequestedEventUpdateResultsInLoggingAndTermination)
{
    const auto el_failure = [this]() {
        const auto& update_requested = server.ExpectUpdateEventRequest(kEventId);
        EXPECT_TRUE(client0->RequestEventUpdate(kEventId));
        WaitForAtomics(update_requested);

        EXPECT_CALL(cc_callbacks, OnRequestedEventUpdate(_, _, _)).WillOnce(DeleteClient(client0));

        server.UpdateRequestedEvent(kEventId, EmptyPayload());
    };
    EXPECT_DEATH(el_failure(), expected_message);
}

TEST_F(ClientConnectorDeathTest, ClientDeletionByOnMethodReplyResultsInLoggingAndTermination)
{
    const auto el_failure = [this]() {
        auto reply_callback = server.ExpectAndReturnMethodCall(kMethodId, EmptyPayload());
        const auto delete_client_cb = [this](const MethodResult& /*mr*/) {
            client0.reset();
        };
        ASSERT_TRUE(
            client0->CallMethod(kMethodId, EmptyPayload(), MethodCallReplyData{delete_client_cb, std::nullopt}));
        ASSERT_EQ(std::future_status::ready, reply_callback.wait_for(std::chrono::milliseconds{0}));
        reply_callback.get()->Reply(MethodResult{ApplicationReturn{EmptyPayload()}});
    };
    EXPECT_DEATH(el_failure(), expected_message);
}

#endif

class ClientConnectorOutOfBoundsTest : public SingleConnectionTest
{
  protected:
    const score::Result<void> out_of_range = score::MakeUnexpected(Error::kLogicErrorIdOutOfRange);
};

TEST_F(ClientConnectorOutOfBoundsTest, SubscribeEventWithOutOfBoundsIndexReturnsOutOfRange)
{
    Trace("Socom.CR_Socom_NoExceptionsAndErrorReporting",
          "a connected client connector",
          "SubscribeEvent is called with an out-of-range event identifier",
          "kLogicErrorIdOutOfRange is returned via score::Result");

    ServerData server{connector_factory};
    ClientConnectorCallbacksMock callbacks;
    const auto client0 = connector_factory.CreateAndConnect(callbacks);

    EXPECT_EQ(out_of_range, client0->SubscribeEvent(static_cast<EventId>(max_event_id + 1U), EventMode::kUpdate));
}

TEST_F(ClientConnectorOutOfBoundsTest, UnsubscribeEventWithOutOfBoundsIndexReturnsOutOfRange)
{
    Trace("Socom.CR_Socom_NoExceptionsAndErrorReporting",
          "a connected client connector",
          "UnsubscribeEvent is called with an out-of-range event identifier",
          "kLogicErrorIdOutOfRange is returned via score::Result");

    ServerData server{connector_factory};
    ClientConnectorCallbacksMock callbacks;
    const auto client0 = connector_factory.CreateAndConnect(callbacks);

    EXPECT_EQ(out_of_range, client0->UnsubscribeEvent(static_cast<EventId>(max_event_id + 1U)));
}

TEST_F(ClientConnectorOutOfBoundsTest, RequestEventUpdateWithOutOfBoundsIndexReturnsOutOfRange)
{
    Trace("Socom.CR_Socom_NoExceptionsAndErrorReporting",
          "a connected client connector",
          "RequestEventUpdate is called with an out-of-range event identifier",
          "kLogicErrorIdOutOfRange is returned via score::Result");

    ServerData server{connector_factory};
    ClientConnectorCallbacksMock callbacks;
    const auto client0 = connector_factory.CreateAndConnect(callbacks);

    EXPECT_EQ(out_of_range, client0->RequestEventUpdate(static_cast<EventId>(max_event_id + 1U)));
}

TEST_F(ClientConnectorOutOfBoundsTest, CallMethodWithOutOfBoundsIndexReturnsOutOfRange)
{
    Trace("Socom.CR_Socom_NoExceptionsAndErrorReporting",
          "a connected client connector",
          "CallMethod is called with an out-of-range method identifier",
          "kLogicErrorIdOutOfRange is returned via score::Result");

    ServerData server{connector_factory};
    ClientConnectorCallbacksMock callbacks;
    MethodReplyCallbackMock mrcb;
    const auto client0 = connector_factory.CreateAndConnect(callbacks);

    const auto out_of_range_method = score::MakeUnexpected(Error::kLogicErrorIdOutOfRange);
    EXPECT_EQ(out_of_range_method,
              client0->CallMethod(static_cast<MethodId>(max_method_id + 1U),
                                  EmptyPayload(),
                                  MethodCallReplyData{mrcb.AsFunction(), std::nullopt}));
}

TEST_F(ClientConnectorOutOfBoundsTest, ResultCompareOperator)
{
    const auto result_value = score::Result<std::uint8_t>(42U);
    const auto result_error = score::MakeUnexpected(Error::kLogicErrorIdOutOfRange);

    EXPECT_TRUE(result_value == result_value);
    EXPECT_TRUE(result_error == result_error);
    EXPECT_FALSE(result_error == result_value);
    EXPECT_FALSE(result_value == result_error);
}

TEST_F(ClientConnectorOutOfBoundsTest, ResultCompareOperatorWithVoid)
{
    const auto result_error_void = score::MakeUnexpected(Error::kLogicErrorIdOutOfRange);
    const auto result_value_void = score::Result<void>();

    EXPECT_TRUE(result_value_void == result_value_void);
    EXPECT_TRUE(result_error_void == result_error_void);
    EXPECT_FALSE(result_value_void == result_error_void);
    EXPECT_FALSE(result_error_void == result_value_void);
}

}  // namespace
}  // namespace score::socom
