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
#include "score/socom/event.h"
#include "score/socom/clients_t.h"
#include "score/socom/server_connector.h"
#include "score/socom/server_t.h"
#include "score/socom/single_connection_test_fixture.h"
#include "score/socom/temporary_event_subscription.h"
#include "score/socom/utilities.h"
#include "score/socom/vector_payload.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <utility>
#include <vector>

namespace score::socom
{
namespace
{

using ::testing::_;

void Trace(const char* const requirements, const char* const given, const char* const when, const char* const then)
{
    ::testing::Test::RecordProperty("lobster-tracing", requirements);
    ::testing::Test::RecordProperty("given", given);
    ::testing::Test::RecordProperty("when", when);
    ::testing::Test::RecordProperty("then", then);
}

using EventTest = SingleConnectionTest;

TEST(EventTypesTest, DataTypes)
{
    EXPECT_TRUE((std::is_same_v<EventId, std::uint16_t>));

    EXPECT_EQ(std::is_enum_v<EventMode>, true);
    EXPECT_EQ(static_cast<std::uint8_t>(EventMode::kUpdate), 0x00U);
    EXPECT_EQ(static_cast<std::uint8_t>(EventMode::kUpdateAndInitialValue), 0x01U);

    EXPECT_EQ(std::is_enum_v<EventState>, true);
    EXPECT_EQ(static_cast<std::uint8_t>(EventState::kUnsubscribed), 0x00U);
    EXPECT_EQ(static_cast<std::uint8_t>(EventState::kSubscribed), 0x01U);
}

TEST_F(EventTest, FirstEventSubscriptionCallsOnEventSubscriptionChange)
{
    ServerData server{connector_factory};
    ClientData client0{connector_factory};

    const auto& unsubscribed = server.ExpectOnEventSubscriptionChange(kEventId, EventState::kUnsubscribed);

    {
        const auto& subscribed = server.ExpectOnEventSubscriptionChange(kEventId, EventState::kSubscribed);

        const auto sub = client0.CreateEventSubscription(kEventId);

        WaitForAtomics(subscribed);

        EXPECT_FALSE(unsubscribed);
    }
    WaitForAtomics(unsubscribed);
}

TEST_F(EventTest, ServerSendsEventWhichIsReceivedBySubscribedClient)
{
    Trace("Socom.CR_Socom_EventDelivery",
          "a client subscribed to an event on a connected server connector",
          "the server publishes empty and non-empty payloads via UpdateEvent",
          "the subscribed client receives each event update with the exact published payload");

    std::vector<Payload> payloads{};
    payloads.emplace_back(EmptyPayload());
    payloads.emplace_back(ClonePayload(real_payload));

    for (const auto& payload : payloads)
    {
        ServerData server{connector_factory};
        ClientData client0{connector_factory};

        server.ExpectEventSubscription(kEventId);
        const auto sub = client0.CreateEventSubscription(kEventId);

        client0.ExpectEventUpdate(kEventId, payload);

        server.UpdateEvent(kEventId, payload);
    }
}

TEST_F(EventTest, ClientRequestsEventUpdateAndReceivesEventUpdate)
{
    ServerData server{connector_factory};
    ClientData client0{connector_factory};

    server.ExpectEventSubscription(kEventId);
    const auto sub = client0.CreateEventSubscription(kEventId);

    server.ExpectAndRespondUpdateEventRequest(kEventId, EmptyPayload());

    WaitForAtomics(client0.ExpectAndRequestEventUpdate(kEventId, EmptyPayload()));
}

TEST_F(EventTest, ClientRequestsEventUpdateAndServerRespondsWithUpdateRequestedEvent)
{
    Trace("Socom.CR_Socom_EventDelivery",
          "a subscribed client that requests an event update",
          "the server responds via UpdateRequestedEvent with a payload",
          "the client receives the requested update with the published payload");

    ServerData server{connector_factory};
    ClientData client0{connector_factory};

    server.ExpectEventSubscription(kEventId);
    const auto sub = client0.CreateEventSubscription(kEventId);

    const auto& update_requested = server.ExpectUpdateEventRequest(kEventId);

    client0.RequestEventUpdate(kEventId);
    const auto& update_received = client0.ExpectRequestedEventUpdate(kEventId, real_payload);
    WaitForAtomics(update_requested);
    server.UpdateRequestedEvent(kEventId, real_payload);
    WaitForAtomics(update_received);

    const auto& update_requested1 = server.ExpectUpdateEventRequest(kEventId);
    client0.RequestEventUpdate(kEventId);
    WaitForAtomics(update_requested1);
}

TEST_F(EventTest, ClientRequestsEventUpdateAndServerConnectorRespondsWithUpdateEvent)
{
    ServerConnectorCallbacksMock callbacks;
    EnabledServerConnector::Uptr server = connector_factory.CreateAndEnable(callbacks);
    ClientData client{connector_factory};

    EXPECT_CALL(callbacks, OnEventSubscriptionChange(_, _, _)).Times(2);

    auto subscription = client.CreateEventSubscription(kEventId);
    client.SubscribeEvent(kEventId);

    EXPECT_CALL(callbacks, OnEventUpdateRequest(_, kEventId))
        .WillOnce([this](EnabledServerConnector& connector, const EventId& eid) {
            const auto event_mode = connector.GetEventMode(eid);
            const auto expected_mode = score::Result<EventMode>{EventMode::kUpdate};
            EXPECT_EQ(expected_mode, event_mode);

            EXPECT_TRUE(connector.UpdateEvent(eid, ClonePayload(real_payload)));
        });

    const auto& expect_event_update = client.ExpectEventUpdate(kEventId, real_payload);
    client.RequestEventUpdate(kEventId);
    WaitForAtomics(expect_event_update);
}

TEST_F(EventTest, ClientRequestsEventUpdateWithDataAndReceivesEventUpdate)
{
    Trace("Socom.CR_Socom_EventDelivery",
          "a subscribed client connected to an enabled server",
          "the client requests an event update and the server responds with a non-empty payload",
          "the client receives the requested event update with the exact payload");

    ServerData server{connector_factory};
    server.ExpectEventSubscription(kEventId);
    ClientData client0{connector_factory};

    const auto sub = client0.CreateEventSubscription(kEventId);

    server.ExpectAndRespondUpdateEventRequest(kEventId, real_payload);
    WaitForAtomics(client0.ExpectAndRequestEventUpdate(kEventId, real_payload));
}

TEST_F(EventTest, ServerUpdatesRequestedEventWithoutRequestAndClientReceivesNoUpdate)
{
    ServerData server{connector_factory};
    ClientData client0{connector_factory};

    const auto& subscribed = server.ExpectOnEventSubscriptionChange(kEventId, EventState::kSubscribed);
    const auto& unsubscribed = server.ExpectOnEventSubscriptionChange(kEventId, EventState::kUnsubscribed);
    {
        const auto sub0 = client0.CreateEventSubscription(kEventId);
        WaitForAtomics(subscribed);

        server.UpdateRequestedEvent(kEventId, EmptyPayload());
    }
    WaitForAtomics(unsubscribed);
}

TEST_F(EventTest, ClientRequestsManyEventUpdatesAndReceivesEventUpdates)
{
    ServerData server{connector_factory};
    ClientData client0{connector_factory};

    const auto& subscribed = server.ExpectOnEventSubscriptionChange(kEventId, EventState::kSubscribed);
    server.ExpectOnEventSubscriptionChangeNosync(kEventId, EventState::kUnsubscribed);
    const auto sub0 = client0.CreateEventSubscription(kEventId);
    WaitForAtomics(subscribed);

    for (std::size_t i{0U}; i < 100U; ++i)
    {
        server.ExpectAndRespondUpdateEventRequest(kEventId, EmptyPayload());
        const auto& event_received = client0.ExpectAndRequestEventUpdate(kEventId, EmptyPayload());
        WaitForAtomics(event_received);
    }
}

TEST_F(EventTest, ClientRequestsManyEventUpdatesWhichAreCachedByTheMiddlewareAndClientReceivesOneEventUpdate)
{
    ServerData server{connector_factory};
    ClientData client0{connector_factory};

    const auto& subscribed = server.ExpectOnEventSubscriptionChange(kEventId, EventState::kSubscribed);
    server.ExpectOnEventSubscriptionChangeNosync(kEventId, EventState::kUnsubscribed);
    const auto sub0 = client0.CreateEventSubscription(kEventId);
    WaitForAtomics(subscribed);

    const auto& event_received = client0.ExpectRequestedEventUpdate(kEventId, EmptyPayload());

    const auto& server_received_request = server.ExpectUpdateEventRequest(kEventId);
    for (std::size_t i{0U}; i < 100U; ++i)
    {
        client0.RequestEventUpdate(kEventId);
    }
    WaitForAtomics(server_received_request);

    server.UpdateRequestedEvent(kEventId, EmptyPayload());
    WaitForAtomics(event_received);
}

TEST_F(EventTest, ClientSubscribesEventWithUpdateAndInitialValue)
{
    ServerData server{connector_factory};
    ClientData client0{connector_factory};

    server.ExpectEventSubscription(kEventId);
    const auto sub =
        client0.CreateEventSubscription(server, kEventId, TemporaryEventSubscription::Brokenness::kNoServerResponse);
}

TEST_F(EventTest, ClientSubscribesEventWithUpdateAndInitialValueFollowedByRequestEventUpdate)
{
    ServerData server{connector_factory};
    ClientData client0{connector_factory};

    server.ExpectEventSubscription(kEventId);
    const auto sub =
        client0.CreateEventSubscription(server, kEventId, TemporaryEventSubscription::Brokenness::kNoServerResponse);

    client0.RequestEventUpdate(kEventId);
}

TEST_F(EventTest, MiddlewareCachesEventUpdateRequestsUntilServerAnswers)
{
    ServerData server{connector_factory};
    ClientData client0{connector_factory};

    server.ExpectEventSubscription(kEventId);
    const auto sub =
        client0.CreateEventSubscription(server, kEventId, TemporaryEventSubscription::Brokenness::kNoServerResponse);

    const auto& callback_called = client0.ExpectRequestedEventUpdate(kEventId, EmptyPayload());
    server.UpdateRequestedEvent(kEventId, EmptyPayload());
    WaitForAtomics(callback_called);

    const auto& event_requested = server.ExpectUpdateEventRequest(kEventId);
    client0.RequestEventUpdate(kEventId);
    WaitForAtomics(event_requested);
}

TEST_F(EventTest, AllocateEventPayloadWithOutOfBoundsEventIdReturnsLogicErrorIdOutOfRange)
{
    Trace("Socom.CR_Socom_NoExceptionsAndErrorReporting",
          "an enabled server connector",
          "AllocateEventPayload is called with an out-of-range event identifier",
          "ServerConnectorError::kLogicErrorIdOutOfRange is returned via score::Result");

    ServerData server{connector_factory};

    const auto payload = server.GetConnector().AllocateEventPayload(static_cast<EventId>(kEventId + 1U));
    EXPECT_FALSE(payload);
    EXPECT_EQ(payload.error(), ServerConnectorError::kLogicErrorIdOutOfRange);
}

TEST_F(EventTest, AllocateEventPayloadWithoutSubscribedClientReturnsNoClientSubscribedForEventError)
{
    Trace("Socom.CR_Socom_NoExceptionsAndErrorReporting",
          "an enabled server connector with no client subscribed to the event",
          "AllocateEventPayload is called for that event",
          "ServerConnectorError::kRuntimeErrorNoClientSubscribedForEvent is returned via score::Result");

    ServerData server{connector_factory};
    ClientData client0{connector_factory};

    const auto payload = server.GetConnector().AllocateEventPayload(kEventId);
    EXPECT_FALSE(payload);
    EXPECT_EQ(payload.error(), ServerConnectorError::kRuntimeErrorNoClientSubscribedForEvent);
}

TEST_F(EventTest, AllocateEventPayloadWithSubscribedClientReturnsPayload)
{
    ServerData server{connector_factory};
    ClientData client0{connector_factory};

    server.ExpectEventSubscription(kEventId);
    const auto sub = client0.CreateEventSubscription(kEventId);

    score::Result<WritablePayload> wpayload{MakeWritableVectorPayload(64U)};
    const auto* const ptr = wpayload->Data().data();

    const auto& expect_event_payload_allocation = client0.ExpectEventPayloadAllocation(kEventId, std::move(wpayload));

    const auto payload = server.GetConnector().AllocateEventPayload(kEventId);
    EXPECT_TRUE(payload);
    EXPECT_EQ(payload->Data().data(), ptr);
    WaitForAtomics(expect_event_payload_allocation);
}

}  // namespace
}  // namespace score::socom
