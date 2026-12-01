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
#include "score/socom/server_connector.h"
#include "score/socom/server_t.h"
#include "score/socom/single_connection_test_fixture.h"
#include "score/socom/utilities.h"

#include <gtest/gtest.h>

#include <atomic>
#include <memory>
#include <thread>
#include <utility>

namespace score::socom
{
namespace
{

void Trace(const char* const requirements, const char* const given, const char* const when, const char* const then)
{
    ::testing::Test::RecordProperty("lobster-tracing", requirements);
    ::testing::Test::RecordProperty("given", given);
    ::testing::Test::RecordProperty("when", when);
    ::testing::Test::RecordProperty("then", then);
}

TEST_F(SingleConnectionTest, SCOffered)
{
    ServerData server{connector_factory};

    ClientData client0{connector_factory};
}

TEST_F(SingleConnectionTest, OfferSC)
{
    Trace("Socom.CR_Socom_ConnectorLifecycle",
          "a registered client connector waiting for a matching service",
          "a disabled server connector is enabled",
          "the client connector is notified that the service is available");

    ClientData client0{connector_factory, ClientData::NoConnectHelper::kNoConnect};

    const auto& available = client0.ExpectServiceStateChange(ServiceState::kAvailable);

    ServerData server{connector_factory};

    WaitForAtomics(available);

    client0.ExpectServiceStateChange(ServiceState::kNotAvailable);
}

TEST_F(SingleConnectionTest, StopOfferSC)
{
    Trace("Socom.CR_Socom_ConnectorLifecycle",
          "an enabled server connector connected to a client connector",
          "the enabled server connector is disabled",
          "the client connector is disconnected and notified that the service is unavailable");

    ServerData server{connector_factory};
    ClientData client0{connector_factory};

    const auto& not_available = client0.ExpectServiceStateChange(ServiceState::kNotAvailable);

    auto scd = server.Disable();

    WaitForAtomics(not_available);
    EXPECT_FALSE(client0.IsServiceAvailable());
}

TEST_F(SingleConnectionTest, ReOfferSC)
{
    Trace("Socom.CR_Socom_ConnectorLifecycle",
          "an enabled server connector connected to a client connector",
          "the server connector is disabled and enabled again",
          "the client connector is notified unavailable and then available again");

    ServerData server{connector_factory};
    ClientData client0{connector_factory};

    const auto& not_available = client0.ExpectServiceStateChange(ServiceState::kNotAvailable);
    auto scd = server.Disable();
    WaitForAtomics(not_available);

    const auto& available = client0.ExpectServiceStateChange(ServiceState::kAvailable);

    server.Enable(std::move(scd));
    WaitForAtomics(available);
}

TEST_F(SingleConnectionTest, DestroyingConnectedClientConnectorWorks)
{
    ServerData server{connector_factory};
    auto client0 = std::make_unique<ClientData>(connector_factory);

    client0 = nullptr;
}

TEST_F(SingleConnectionTest, ServerIsDestroyedBeforeClient)
{
    Trace("Socom.CR_Socom_ConnectorLifecycle",
          "an enabled server connector connected to a client connector",
          "the enabled server connector is destroyed while the client still exists",
          "the client connector is disconnected and notified that the service is unavailable");

    auto server = std::make_unique<ServerData>(connector_factory);
    ClientData client0{connector_factory};

    client0.ExpectServiceStateChange(ServiceState::kNotAvailable);

    server = nullptr;
    EXPECT_FALSE(client0.IsServiceAvailable());
}

TEST_F(SingleConnectionTest, ServerIsDestroyedBeforeClientAndEventSubscription)
{
    auto server = std::make_unique<ServerData>(connector_factory);
    ClientData client0{connector_factory};

    const auto& wait_subscribed = server->ExpectOnEventSubscriptionChange(kEventId, EventState::kSubscribed);
    const auto sub0 = client0.CreateEventSubscription(kEventId);
    WaitForAtomics(wait_subscribed);

    client0.ExpectServiceStateChange(ServiceState::kNotAvailable);

    server = nullptr;
    EXPECT_FALSE(client0.IsServiceAvailable());
}

TEST_F(SingleConnectionTest, DisablingServerMakesClientLoseEventSubscription)
{
    Trace("Socom.CR_Socom_ConnectorLifecycle",
          "a connected client subscribed to an event on an enabled server",
          "the server connector is disabled and re-enabled",
          "the client loses the previous subscription and receives no further event updates");

    ServerData server{connector_factory};
    ClientData client0{connector_factory};

    const auto& wait_subscribed = server.ExpectOnEventSubscriptionChange(kEventId, EventState::kSubscribed);
    const auto sub0 = client0.CreateEventSubscription(kEventId);
    WaitForAtomics(wait_subscribed);

    const auto& event_received = client0.ExpectEventUpdate(kEventId, real_payload);
    server.UpdateEvent(kEventId, real_payload);
    WaitForAtomics(event_received);

    client0.ExpectServiceStateChange(ServiceState::kNotAvailable);
    auto dsc = server.Disable();
    client0.ExpectServiceStateChange(ServiceState::kAvailable);
    server.Enable(std::move(dsc));

    server.UpdateEvent(kEventId, real_payload);
}

TEST_F(SingleConnectionTest, ClientAvailabilityQueryDuringServerDisableDoesNotRaceOrDeadlock)
{
    std::atomic<bool> available_seen{false};
    std::atomic<bool> not_available_seen{false};
    std::atomic<bool> reconnected_seen{false};

    ServerData server{connector_factory};
    ClientData client0{
        connector_factory,
        ClientData::NoConnectHelper::kMightConnect,
        [&available_seen, &not_available_seen, &reconnected_seen](
            const ClientConnector& cc, const ServiceState state, const ServerServiceInterfaceDefinition& /*conf*/) {
            if (state == ServiceState::kAvailable)
            {
                EXPECT_TRUE(cc.IsServiceAvailable());
                if (available_seen.exchange(true, std::memory_order_acq_rel))
                {
                    reconnected_seen.store(true, std::memory_order_release);
                }
            }
            else
            {
                EXPECT_FALSE(cc.IsServiceAvailable());
                not_available_seen.store(true, std::memory_order_release);
            }
        }};
    WaitForAtomics(available_seen);

    class PollerGuard final
    {
      public:
        explicit PollerGuard(const ClientData& client)
            : worker_{[this, &client]() {
                  while (!stop_.load(std::memory_order_acquire))
                  {
                      static_cast<void>(client.IsServiceAvailable());
                      std::this_thread::yield();
                  }
              }}
        {
        }

        PollerGuard(const PollerGuard&) = delete;
        PollerGuard& operator=(const PollerGuard&) = delete;
        PollerGuard(PollerGuard&&) = delete;
        PollerGuard& operator=(PollerGuard&&) = delete;

        ~PollerGuard()
        {
            stop_.store(true, std::memory_order_release);
            if (worker_.joinable())
            {
                worker_.join();
            }
        }

      private:
        std::atomic<bool> stop_{false};
        std::thread worker_;
    };

    const PollerGuard poller{client0};

    auto scd = server.Disable();
    WaitForAtomics(not_available_seen);
    EXPECT_FALSE(client0.IsServiceAvailable());

    server.Enable(std::move(scd));
    WaitForAtomics(reconnected_seen);
    EXPECT_TRUE(client0.IsServiceAvailable());
}

}  // namespace
}  // namespace score::socom
