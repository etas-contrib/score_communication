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
#include "score/socom/server_t.h"
#include "score/socom/service_interface_definition.h"
#include "score/socom/single_connection_test_fixture.h"
#include "score/socom/utilities.h"
#include "score/socom/vector_payload.h"

#include <gtest/gtest.h>

#include <atomic>
#include <cstddef>
#include <future>

namespace score::socom
{
namespace
{

using MultiConnectionTest = SingleConnectionTest;

TEST_F(MultiConnectionTest, ClientAndServerInDifferentThreadsCommunicateRaceFree)
{
    const auto mr = MethodResult{ApplicationReturn(ClonePayload(real_payload))};
    static constexpr std::size_t kNumMethodCalls{100U};
    static constexpr std::size_t kNumEvents{1000U};

    ServerData server{connector_factory};
    server.ExpectEventSubscription(kEventId);

    ClientData client{connector_factory};
    const auto sub0 = client.CreateEventSubscription(kEventId);
    // Google Mock does not allow EXPECT_CALL statements concurrently from multiple threads
    server.ExpectAndRespondMethodCalls(kNumMethodCalls, kMethodId, EmptyPayload(), mr);
    const auto& events_received = client.ExpectEventUpdates(kNumEvents, kEventId, real_payload);

    const auto server_thread = [this, &server]() {
        for (std::size_t i{0U}; i < kNumEvents; ++i)
        {
            server.UpdateEvent(kEventId, real_payload);
        }
    };

    const auto client_thread = [&mr, &client]() {
        WaitForAtomics(client.ExpectAndCallMethods(kNumMethodCalls, kMethodId, EmptyPayload(), mr));
    };

    auto server_return = std::async(std::launch::async, server_thread);
    auto client_return = std::async(std::launch::async, client_thread);
    WaitForAtomics(events_received);
    server_return.get();
    client_return.get();
}

TEST_F(MultiConnectionTest, ClientAndServerCreatedInDifferentThreadsCommunicateRaceFree)
{
    const auto mr = MethodResult{ApplicationReturn(ClonePayload(real_payload))};
    static constexpr std::size_t kNumMethodCalls{100U};
    static constexpr std::size_t kNumEvents{1000U};

    std::atomic<bool> client_done{false};
    std::atomic<bool> client_ready{false};
    std::atomic<bool> server_ready{false};

    const auto server_thread = [this, &mr, &server_ready, &client_ready, &client_done]() {
        ServerData server{connector_factory};
        server.ExpectEventSubscription(kEventId);

        server.ExpectAndRespondMethodCalls(kNumMethodCalls, kMethodId, EmptyPayload(), mr);
        server_ready = true;
        WaitForAtomics(client_ready);
        for (std::size_t i{0U}; i < kNumEvents; ++i)
        {
            server.UpdateEvent(kEventId, real_payload);
        }
        WaitForAtomics(client_done);
    };

    const auto client_thread = [this, &mr, &server_ready, &client_ready, &client_done]() {
        {
            WaitForAtomics(server_ready);
            ClientData client{connector_factory};
            const auto sub0 = client.CreateEventSubscription(kEventId);
            const auto& events_received = client.ExpectEventUpdates(kNumEvents, kEventId, real_payload);
            client_ready = true;
            WaitForAtomics(client.ExpectAndCallMethods(kNumMethodCalls, kMethodId, EmptyPayload(), mr));
            WaitForAtomics(events_received);
        }
        client_done = true;
    };

    auto server_return = std::async(std::launch::async, server_thread);
    auto client_return = std::async(std::launch::async, client_thread);
    server_return.get();
    client_return.get();
}

}  // namespace
}  // namespace score::socom
