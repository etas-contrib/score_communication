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
#include "score/socom/multi_threaded_test_template.h"
#include "score/socom/payload.h"
#include "score/socom/server_t.h"
#include "score/socom/single_connection_test_fixture.h"

#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <future>
#include <tuple>
#include <utility>

namespace score::socom
{
namespace
{

bool AlwaysSuccessful()
{
    return true;
}

auto IsReady(std::shared_future<void> future)
{
    return [future = std::move(future)]() {
        return std::future_status::ready == future.wait_for(std::chrono::milliseconds{0});
    };
}

class ClientMultiThreadingTest : public SingleConnectionTest
{
  protected:
    ServerData server{connector_factory};
    ClientData client{connector_factory};
    const std::size_t minimum_num_event_updates = 100U;
    const std::size_t min_method_calls = 100U;
};

TEST_F(ClientMultiThreadingTest, SubscribeEventIsCalledByTwoThreadsWithoutRaceConditions)
{
    server.ExpectEventSubscription(kEventId);

    const auto events_received =
        client.ExpectEventUpdatesMinNumber(minimum_num_event_updates, kEventId, EmptyPayload()).share();

    const auto subscribe_event = [this]() {
        client.SubscribeEvent(kEventId);
    };
    const auto update_event = [this]() {
        server.UpdateEvent(kEventId, EmptyPayload());
    };

    MultiThreadedTestTemplate({update_event, subscribe_event, subscribe_event}, IsReady(events_received));

    // Ensure server.ExpectEventSubscription(kEventId) is always fulfilled.
    client.SubscribeEvent(kEventId);
}

TEST_F(ClientMultiThreadingTest, UnsubscribeEventIsCalledByTwoThreadsWithoutRaceConditions)
{
    const auto unsubscribe_event = [this]() {
        client.UnsubscribeEvent(kEventId);
    };

    MultiThreadedTestTemplate({unsubscribe_event, unsubscribe_event}, AlwaysSuccessful);
}

TEST_F(ClientMultiThreadingTest, RequestEventUpdateIsCalledByTwoThreadsWithoutRaceConditions)
{
    server.ExpectEventSubscription(kEventId);
    client.SubscribeEvent(kEventId);
    server.ExpectUpdateEventRequests(kEventId);

    const auto events_received =
        client.ExpectRequestedEventUpdatesMinNumber(minimum_num_event_updates, kEventId, EmptyPayload()).share();

    const auto request_event_update = [this]() {
        client.RequestEventUpdate(kEventId);
    };
    const auto update_event = [this]() {
        server.UpdateRequestedEvent(kEventId, EmptyPayload());
    };

    MultiThreadedTestTemplate({update_event, request_event_update, request_event_update}, IsReady(events_received));

    // Ensure server.ExpectUpdateEventRequests(kEventId) is always fulfilled.
    client.RequestEventUpdate(kEventId);
}

TEST_F(ClientMultiThreadingTest, CallMethodIsCalledByTwoThreadsWithoutRaceConditions)
{
    const auto method_called = server.ExpectMethodCalls(min_method_calls, kMethodId, EmptyPayload()).share();

    const auto call_method = [this]() {
        std::ignore = client.CallMethodFireAndForgetAndReturnInvocation(kMethodId, EmptyPayload());
    };

    MultiThreadedTestTemplate({call_method, call_method}, IsReady(method_called));
}

}  // namespace
}  // namespace score::socom
