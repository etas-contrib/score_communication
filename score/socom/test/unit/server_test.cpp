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
#include "score/socom/connector_factory.h"
#include "score/socom/event.h"
#include "score/socom/method.h"
#include "score/socom/payload.h"
#include "score/socom/server_connector.h"
#include "score/socom/server_t.h"
#include "score/socom/service_interface_definition.h"
#include "score/socom/single_connection_test_fixture.h"
#include "score/socom/socom_mocks.h"
#include "score/socom/utilities.h"

#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <memory>
#include <string>
#include <utility>

namespace score::socom
{
namespace
{

using score::Result;
using ::testing::_;
using ::testing::StaticAssertTypeEq;

void Trace(const char* const requirements, const char* const given, const char* const when, const char* const then)
{
    ::testing::Test::RecordProperty("lobster-tracing", requirements);
    ::testing::Test::RecordProperty("given", given);
    ::testing::Test::RecordProperty("when", when);
    ::testing::Test::RecordProperty("then", then);
}

class ServerConnectorTest : public SingleConnectionTest
{
  protected:
    ServerConnectorCallbacksMock callbacks;

    score::Result<void> ok;
    const score::Result<DisabledServerConnector::Uptr> callback_missing =
        score::MakeUnexpected(ConstructionError::kCallbackMissing);

    EventSubscriptionChangeCallbackMock esccb;
    EventRequestUpdateCallbackMock eruc;
    MethodCallCallbackMock mccb;
    MethodCallPayloadAllocateCallbackMock mpacb;
};

TEST_F(ServerConnectorTest, ConstructDestruct)
{
    auto scd = connector_factory.CreateServerConnectorWithResult(callbacks);

    StaticAssertTypeEq<decltype(scd), Result<DisabledServerConnector::Uptr>>();
    EXPECT_TRUE(scd.has_value());
}

TEST_F(ServerConnectorTest, ConfigurationAndInstanceIsAsExpected)
{
    DisabledServerConnector::Uptr scd{connector_factory.CreateServerConnector(callbacks)};

    const auto& service_cfg_disabled = scd->GetConfiguration();
    EXPECT_EQ(service_cfg_disabled.GetInterface(), service_interface);
    EXPECT_EQ(service_cfg_disabled.GetNumMethods(), num_methods);
    EXPECT_EQ(service_cfg_disabled.GetNumEvents(), num_events);

    EXPECT_EQ(scd->GetServiceInstance(), service_instance);

    EnabledServerConnector::Uptr sce{DisabledServerConnector::Enable(std::move(scd))};

    const auto validate_configuration = [this](const auto& connector) {
        const auto& service_cfg_enabled = connector.GetConfiguration();
        EXPECT_EQ(service_cfg_enabled.GetInterface(), service_interface);
        EXPECT_EQ(service_cfg_enabled.GetNumMethods(), num_methods);
        EXPECT_EQ(service_cfg_enabled.GetNumEvents(), num_events);
    };

    const auto validate_service_instance = [this](const auto& connector) {
        EXPECT_EQ(connector.GetServiceInstance(), service_instance);
    };

    EXPECT_CALL(callbacks, OnEventSubscriptionChange(_, _, _))
        .Times(2)
        .WillRepeatedly(
            [&validate_configuration, &validate_service_instance](auto& connector, auto /*id*/, auto /*state*/) {
                validate_configuration(connector);
                validate_service_instance(connector);
            });
    ClientData client0{connector_factory};
    const auto subscription = client0.CreateEventSubscription(kEventId);
}

TEST_F(ServerConnectorTest, DisabledServerConnectorMoveConstructorWorks)
{
    DisabledServerConnector::Uptr from{connector_factory.CreateServerConnector(callbacks)};
    DisabledServerConnector::Uptr to{std::move(from)};

    auto esc = DisabledServerConnector::Enable(std::move(to));
    EXPECT_EQ(ok, esc->UpdateEvent(kEventId, ClonePayload(real_payload)));
}

TEST_F(ServerConnectorTest, DisabledServerConnectorMoveAssignmentWorks)
{
    DisabledServerConnector::Uptr from{connector_factory.CreateServerConnector(callbacks)};
    DisabledServerConnector::Uptr to{nullptr};
    to = std::move(from);

    auto esc = DisabledServerConnector::Enable(std::move(to));
    EXPECT_EQ(ok, esc->UpdateEvent(kEventId, ClonePayload(real_payload)));
}

TEST_F(ServerConnectorTest, Enable)
{
    auto scd = connector_factory.CreateServerConnector(callbacks);

    auto sce = DisabledServerConnector::Enable(std::move(scd));

    StaticAssertTypeEq<decltype(sce), EnabledServerConnector::Uptr>();
}

TEST_F(ServerConnectorTest, ConstructDestructNoCallbacksReturnsCallbackMissing)
{
    Trace("Socom.CR_Socom_NoExceptionsAndErrorReporting",
          "a runtime with empty server connector callbacks",
          "MakeServerConnector is called",
          "ConstructionError::kCallbackMissing is returned via score::Result");

    auto scd = connector_factory.CreateServerConnectorWithResult(OptionalReference<ServerConnectorCallbacksMock>{});

    StaticAssertTypeEq<decltype(scd), score::Result<DisabledServerConnector::Uptr>>();

    EXPECT_EQ(callback_missing, scd);
}

TEST_F(ServerConnectorTest, WhenCallbackMissingCreationReturnsCallbackMissing)
{
    Trace("Socom.CR_Socom_NoExceptionsAndErrorReporting",
          "server connector callback sets each missing one required callback",
          "MakeServerConnector is called for each incomplete callback set",
          "ConstructionError::kCallbackMissing is returned via score::Result");

    std::array<DisabledServerConnector::Callbacks, 4U> server_callbacks_array = {
        DisabledServerConnector::Callbacks{nullptr, esccb.AsFunction(), eruc.AsFunction(), mpacb.AsFunction()},
        DisabledServerConnector::Callbacks{mccb.AsFunction(), nullptr, eruc.AsFunction(), mpacb.AsFunction()},
        DisabledServerConnector::Callbacks{mccb.AsFunction(), esccb.AsFunction(), nullptr, mpacb.AsFunction()},
        DisabledServerConnector::Callbacks{mccb.AsFunction(), esccb.AsFunction(), eruc.AsFunction(), nullptr},
    };

    for (auto& server_callbacks : server_callbacks_array)
    {
        const auto scd = connector_factory.CreateServerConnectorWithResult(std::move(server_callbacks));

        EXPECT_EQ(callback_missing, scd);
    }
}

TEST_F(ServerConnectorTest, NoSubscribedClientReturnsUpdate)
{
    const ServerData server{connector_factory};
    ClientData client0{connector_factory};

    EXPECT_EQ(server.GetEventMode(kEventId), EventMode::kUpdate);
}

class ServerConnectorDeathTest : public ServerConnectorTest
{
  protected:
    std::unique_ptr<EnabledServerConnector> server;
    ClientData client0;
    const std::string expected_message{"SOCom error: A callback causes the EnabledServerConnector"};

    ServerConnectorDeathTest() : server{connector_factory.CreateAndEnable(callbacks)}, client0{connector_factory}
    {
        client0.ExpectServiceStateChange(ServiceState::kNotAvailable);
    }

    ~ServerConnectorDeathTest() override
    {
        server.reset();
    }
};

#ifdef WITH_SOCOM_DEADLOCK_DETECTION

TEST_F(ServerConnectorDeathTest, ServerDeletionByOnEventSubscriptionChangeResultsInLoggingAndTermination)
{
    const auto el_failure = [this]() {
        const auto self_destruct = [this](EnabledServerConnector& /*srv*/, EventId /*id*/, EventState /*state*/) {
            server.reset();
        };
        EXPECT_CALL(callbacks, OnEventSubscriptionChange(_, _, _)).WillOnce(self_destruct);

        const auto subscription = client0.CreateEventSubscription(kEventId);
    };

    EXPECT_DEATH(el_failure(), expected_message);
}

TEST_F(ServerConnectorDeathTest,
       ServerDeletionByOnEventSubscriptionChangeAtUnsubscriptionResultsInLoggingAndTermination)
{
    const auto el_failure = [this]() {
        const auto self_destruct = [this](EnabledServerConnector& /*srv*/, EventId /*id*/, EventState /*state*/) {
            server.reset();
        };
        EXPECT_CALL(callbacks, OnEventSubscriptionChange(_, _, EventState::kSubscribed));

        const auto subscription = client0.CreateEventSubscription(kEventId);
        EXPECT_CALL(callbacks, OnEventSubscriptionChange(_, _, EventState::kUnsubscribed)).WillOnce(self_destruct);
    };
    EXPECT_DEATH(el_failure(), expected_message);
}

TEST_F(ServerConnectorDeathTest, ServerDeletionByOnEventSubscriptionChangeWithInitialDataResultsInLoggingAndTermination)
{
    const auto el_failure = [this]() {
        const auto self_destruct = [this](EnabledServerConnector& /*srv*/, EventId /*id*/) {
            server.reset();
        };
        EXPECT_CALL(callbacks, OnEventSubscriptionChange(_, _, _)).Times(2);
        EXPECT_CALL(callbacks, OnEventUpdateRequest(_, _)).WillOnce(self_destruct);
        client0.SubscribeEvent(kEventId, EventMode::kUpdateAndInitialValue);
    };
    EXPECT_DEATH(el_failure(), expected_message);
}

TEST_F(ServerConnectorDeathTest, ServerDeletionByOnEventUpdateRequestResultsInLoggingAndTermination)
{
    const auto el_failure = [this]() {
        EXPECT_CALL(callbacks, OnEventSubscriptionChange(_, _, _));
        const auto subscription = client0.CreateEventSubscription(kEventId);

        const auto self_destruct = [this](EnabledServerConnector& /*srv*/, EventId /*id*/) {
            server.reset();
        };
        EXPECT_CALL(callbacks, OnEventUpdateRequest(_, _)).WillOnce(self_destruct);

        client0.RequestEventUpdate(kEventId);
    };
    EXPECT_DEATH(el_failure(), expected_message);
}

TEST_F(ServerConnectorDeathTest, ServerDeletionByOnMethodCallResultsInLoggingAndTermination)
{
    const auto el_failure = [this]() {
        const auto self_destruct = [this](EnabledServerConnector& /*srv*/,
                                          MethodId /*method_id*/,
                                          const Payload& /*payload*/,
                                          const MethodCallReplyDataOpt& /*reply*/) {
            server.reset();
            return nullptr;
        };

        EXPECT_CALL(callbacks, OnMethodCall(_, _, _, _)).WillOnce(self_destruct);
        client0.CallMethodFireAndForget(kMethodId, EmptyPayload());
    };
    EXPECT_DEATH(el_failure(), expected_message);
}

TEST_F(ServerConnectorDeathTest, ServerDeletionByOnMethodCallReplyResultsInLoggingAndTermination)
{
    const auto el_failure = [this]() {
        const auto empty_reply = [](EnabledServerConnector& /*srv*/,
                                    MethodId /*method_id*/,
                                    const Payload& /*payload*/,
                                    MethodCallReplyDataOpt reply) {
            reply->Reply(MethodResult{ApplicationReturn{}});
            return nullptr;
        };

        EXPECT_CALL(callbacks, OnMethodCall(_, _, _, _)).WillOnce(empty_reply);

        MethodReplyCallback reset_server = [this](const MethodResult& /*mr*/) {
            server.reset();
        };

        client0.CallMethod(kMethodId, EmptyPayload(), std::move(reset_server));
    };
    EXPECT_DEATH(el_failure(), expected_message);
}

#endif

class ServerConnectorGetEventModeTest : public SingleConnectionTest
{
  protected:
    ServerData server{connector_factory};
    ClientData client0{connector_factory};
    const std::atomic<bool>& wait_subscribed{server.ExpectOnEventSubscriptionChange(kEventId, EventState::kSubscribed)};

    void SetUp() override
    {
        SingleConnectionTest::SetUp();
        server.ExpectOnEventSubscriptionChangeNosync(kEventId, EventState::kUnsubscribed);
    }
};

TEST_F(ServerConnectorGetEventModeTest, SubscribedClientReturnsUpdate)
{
    const auto sub = client0.CreateEventSubscription(kEventId);

    WaitForAtomics(wait_subscribed);

    EXPECT_EQ(server.GetEventMode(kEventId), EventMode::kUpdate);
}

TEST_F(ServerConnectorGetEventModeTest, SubscribedClientReturnsUpdateAndInitialValue)
{
    const auto sub =
        client0.CreateEventSubscription(server, kEventId, TemporaryEventSubscription::Brokenness::kNoServerResponse);

    WaitForAtomics(wait_subscribed);

    EXPECT_EQ(server.GetEventMode(kEventId), EventMode::kUpdateAndInitialValue);
}

class ServerConnectorOutOfBoundsTest : public SingleConnectionTest
{
  protected:
    ServerConnectorCallbacksMock callbacks;
    EnabledServerConnector::Uptr server = connector_factory.CreateAndEnable(callbacks);

    score::Result<void> out_of_range = score::MakeUnexpected(ServerConnectorError::kLogicErrorIdOutOfRange);
};

TEST_F(ServerConnectorOutOfBoundsTest, UpdateEventWithOutOfBoundsIndexReturnsOutOfRange)
{
    Trace("Socom.CR_Socom_NoExceptionsAndErrorReporting",
          "an enabled server connector",
          "UpdateEvent is called with an out-of-range event identifier",
          "ServerConnectorError::kLogicErrorIdOutOfRange is returned via score::Result");

    EXPECT_EQ(out_of_range, server->UpdateEvent(static_cast<EventId>(max_event_id + 1U), EmptyPayload()));
}

TEST_F(ServerConnectorOutOfBoundsTest, UpdateRequestedEventWithOutOfBoundsIndexReturnsOutOfRange)
{
    Trace("Socom.CR_Socom_NoExceptionsAndErrorReporting",
          "an enabled server connector",
          "UpdateRequestedEvent is called with an out-of-range event identifier",
          "ServerConnectorError::kLogicErrorIdOutOfRange is returned via score::Result");

    EXPECT_EQ(out_of_range, server->UpdateRequestedEvent(static_cast<EventId>(max_event_id + 1U), EmptyPayload()));
}

TEST_F(ServerConnectorOutOfBoundsTest, OutOfBoundsIndexReturnsOutOfRange)
{
    Trace("Socom.CR_Socom_NoExceptionsAndErrorReporting",
          "an enabled server connector",
          "GetEventMode is called with an out-of-range event identifier",
          "ServerConnectorError::kLogicErrorIdOutOfRange is returned via score::Result");

    const score::Result<EventMode> out_of_range_mode =
        score::MakeUnexpected(ServerConnectorError::kLogicErrorIdOutOfRange);
    EXPECT_EQ(out_of_range_mode, server->GetEventMode(static_cast<EventId>(max_event_id + 1U)));
}

}  // namespace
}  // namespace score::socom
