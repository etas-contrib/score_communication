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
#include "score/socom/event.h"
#include "score/socom/method.h"
#include "score/socom/multi_threaded_test_template.h"
#include "score/socom/payload.h"
#include "score/socom/server_connector.h"
#include "score/socom/service_interface_definition.h"
#include "score/socom/single_connection_test_fixture.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <functional>
#include <mutex>
#include <optional>
#include <tuple>
#include <utility>

namespace score::socom
{
namespace
{

class EventMethodCounter
{
  public:
    void EventReceived()
    {
        events_received_++;
    }

    [[nodiscard]] std::size_t NumEventsReceived() const
    {
        return events_received_.load();
    }

    void MethodResponseReceived()
    {
        method_call_responses_received_++;
    }

    [[nodiscard]] std::size_t NumMethodResponsesReceived() const
    {
        return method_call_responses_received_.load();
    }

    [[nodiscard]] StopCondition CreateStopCondition() const
    {
        return [this]() {
            return (NumEventsReceived() >= kMinEventsReceived) &&
                   (NumMethodResponsesReceived() >= kMinMethodCallResponsesReceived);
        };
    }

  private:
    static constexpr std::size_t kMinEventsReceived{1000U};
    static constexpr std::size_t kMinMethodCallResponsesReceived{1000U};
    std::atomic<std::size_t> events_received_{0U};
    std::atomic<std::size_t> method_call_responses_received_{0U};
};

void SubscribeEvents(const ClientConnector& cc, const std::size_t num_events)
{
    for (std::size_t i{0U}; i < num_events; ++i)
    {
        const auto event_mode = ((i % 2U) == 0U) ? EventMode::kUpdate : EventMode::kUpdateAndInitialValue;
        // SubscribeEvent may legitimately fail when the service disconnects concurrently.
        std::ignore = cc.SubscribeEvent(static_cast<EventId>(i), event_mode);
    }
}

void CallMethods(const ClientConnector& cc,
                 const std::size_t num_methods,
                 const Payload& payload,
                 const std::function<MethodReplyCallback()>& create_method_reply)
{
    for (std::size_t i{0U}; i < num_methods; ++i)
    {
        auto reply_cb = ((i % 2U) == 0U) ? MethodCallReplyDataOpt{std::in_place, create_method_reply(), std::nullopt}
                                         : MethodCallReplyDataOpt{std::nullopt};
        std::ignore = cc.CallMethod(static_cast<MethodId>(i), ClonePayload(payload), std::move(reply_cb));
    }
}

class ConnectionMultiThreadingTest : public SingleConnectionTest
{
  protected:
    EventMethodCounter counter;

    MethodReplyCallback CreateMethodReplyCallback()
    {
        return [this](const MethodResult& /*result*/) {
            counter.MethodResponseReceived();
        };
    }

    DisabledServerConnector::Callbacks CreateServerCallbacks()
    {
        return {
            [](EnabledServerConnector& /*esc*/, MethodId /*mid*/, Payload /*pl*/, const MethodCallReplyDataOpt& reply) {
                if (reply.has_value())
                {
                    reply->Reply(MethodResult{ApplicationReturn{}});
                }
                return MethodInvocation::Uptr{};
            },
            [this](EnabledServerConnector& esc, const EventId& eid, const EventState& /*state*/) {
                EXPECT_TRUE(esc.UpdateEvent(eid, ClonePayload(real_payload)));
            },
            [this](EnabledServerConnector& esc, const EventId& eid) {
                EXPECT_TRUE(esc.UpdateEvent(eid, ClonePayload(real_payload)));
            },
            [](EnabledServerConnector& /*esc*/, const MethodId& mid) -> score::Result<WritablePayload> {
                ADD_FAILURE() << "Unexpected call to on_method_call_payload_allocate for method_id " << mid;
                return score::MakeUnexpected(ServerConnectorError::kLogicErrorIdOutOfRange);
            },
        };
    }

    const std::function<void()> server_thread = [this]() {
        auto esc =
            DisabledServerConnector::Enable(this->connector_factory.CreateServerConnector(CreateServerCallbacks()));

        for (std::size_t i{0U}; i < connector_factory.GetNumEvents(); ++i)
        {
            EXPECT_TRUE(esc->UpdateEvent(static_cast<EventId>(i), ClonePayload(real_payload)));
        }
    };

    ClientConnector::Callbacks CreateClientCallbacks(ServiceStateChangeCallback on_state_change)
    {
        return {
            std::move(on_state_change),
            [this](const ClientConnector& /*cc*/, const EventId& /*eid*/, Payload /*pl*/) {
                counter.EventReceived();
            },
            [this](const ClientConnector& /*cc*/, const EventId& /*eid*/, Payload /*pl*/) {
                counter.EventReceived();
            },
            [](const ClientConnector& /*cc*/, const EventId& eid) -> score::Result<WritablePayload> {
                ADD_FAILURE() << "Unexpected call to on_event_payload_allocate for event_id " << eid;
                return score::MakeUnexpected(ServerConnectorError::kRuntimeErrorNoClientSubscribedForEvent);
            },
        };
    }
};

TEST_F(ConnectionMultiThreadingTest, ClientSubscribesEventsAndCallsMethodsInStateChangeCallbackWithoutRace)
{
    auto on_state_change =
        [this](const ClientConnector& cc, const ServiceState& state, const ServiceInterfaceDefinition& /*conf*/) {
            if (ServiceState::kAvailable == state)
            {
                SubscribeEvents(cc, connector_factory.GetNumEvents());
                CallMethods(cc, connector_factory.GetNumMethods(), real_payload, [this]() {
                    return CreateMethodReplyCallback();
                });
            }
        };

    const auto client_thread = [this, on_state_change]() {
        const auto cc = this->connector_factory.CreateClientConnector(CreateClientCallbacks(on_state_change));
        static_cast<void>(cc);
    };

    MultiThreadedTestTemplate({client_thread, server_thread}, counter.CreateStopCondition());
}

TEST_F(ConnectionMultiThreadingTest, ClientSubscribesEventsServerThreadAndCallsMethodsInOwnThread)
{
    auto on_state_change =
        [this](const ClientConnector& cc, const ServiceState& state, const ServiceInterfaceDefinition& /*conf*/) {
            if (ServiceState::kAvailable == state)
            {
                SubscribeEvents(cc, connector_factory.GetNumEvents());
            }
        };

    const auto client_thread = [this, on_state_change]() {
        const auto cc = this->connector_factory.CreateClientConnector(CreateClientCallbacks(on_state_change));
        CallMethods(*cc, connector_factory.GetNumMethods(), real_payload, [this]() {
            return CreateMethodReplyCallback();
        });
    };

    MultiThreadedTestTemplate({client_thread, server_thread}, counter.CreateStopCondition());
}

TEST_F(ConnectionMultiThreadingTest, ClientCallsMethodsInServerThreadAndSubscribesEventsInOwnThreadWithoutRace)
{
    auto on_state_change =
        [this](const ClientConnector& cc, const ServiceState& state, const ServiceInterfaceDefinition& /*conf*/) {
            if (ServiceState::kAvailable == state)
            {
                CallMethods(cc, connector_factory.GetNumMethods(), real_payload, [this]() {
                    return CreateMethodReplyCallback();
                });
            }
        };

    const auto client_thread = [this, on_state_change]() {
        const auto cc = this->connector_factory.CreateClientConnector(CreateClientCallbacks(on_state_change));
        SubscribeEvents(*cc, connector_factory.GetNumEvents());
    };

    MultiThreadedTestTemplate({client_thread, server_thread}, counter.CreateStopCondition());
}

TEST_F(ConnectionMultiThreadingTest, ClientCallsMethodsAndSubscribesEventsInOwnThreadWithoutRace)
{
    auto on_state_change =
        [](const ClientConnector& /*cc*/, const ServiceState& /*state*/, const ServiceInterfaceDefinition& /*conf*/) {};

    const auto client_thread = [this, on_state_change]() {
        const auto cc = this->connector_factory.CreateClientConnector(CreateClientCallbacks(on_state_change));
        SubscribeEvents(*cc, connector_factory.GetNumEvents());
        CallMethods(*cc, connector_factory.GetNumMethods(), real_payload, [this]() {
            return CreateMethodReplyCallback();
        });
    };

    MultiThreadedTestTemplate({client_thread, server_thread}, counter.CreateStopCondition());
}

TEST_F(ConnectionMultiThreadingTest, ServerConnectsToClientWhileClientDtorIsRunningWithoutDeadlock)
{
    std::mutex mtx_client_destroyed;
    std::condition_variable cv_client_destroyed;
    std::atomic<bool> client_destroyed{true};
    constexpr std::size_t kNumConnectionLimit{5000U};
    constexpr auto kWaitTimeout = std::chrono::milliseconds{100};

    struct State
    {
        std::mutex mtx_connected;
        std::condition_variable cv_connected;
        bool connected{false};
        std::atomic<std::size_t> num_connected{0U};
    };
    State on_state_change_vars;

    const auto on_state_change = [&on_state_change_vars](const ClientConnector& /*cc*/,
                                                         const ServiceState& state,
                                                         const ServiceInterfaceDefinition& /*conf*/) {
        if (ServiceState::kAvailable == state)
        {
            on_state_change_vars.num_connected += 1U;
            const std::lock_guard<std::mutex> lock_connected{on_state_change_vars.mtx_connected};
            on_state_change_vars.connected = true;
            on_state_change_vars.cv_connected.notify_one();
        }
    };

    const auto client_thread = [this,
                                on_state_change,
                                &client_destroyed,
                                &on_state_change_vars,
                                &cv_client_destroyed,
                                &mtx_client_destroyed,
                                kWaitTimeout]() {
        {
            {
                const std::lock_guard<std::mutex> lock_connected{on_state_change_vars.mtx_connected};
                on_state_change_vars.connected = false;
            }
            {
                const std::lock_guard<std::mutex> lock_destroyed{mtx_client_destroyed};
                client_destroyed.store(false, std::memory_order_release);
            }
            const auto cc = this->connector_factory.CreateClientConnector(CreateClientCallbacks(on_state_change));

            std::unique_lock<std::mutex> lock_connected{on_state_change_vars.mtx_connected};
            static_cast<void>(
                on_state_change_vars.cv_connected.wait_for(lock_connected, kWaitTimeout, [&on_state_change_vars]() {
                    return on_state_change_vars.connected;
                }));
        }

        const std::lock_guard<std::mutex> lock_destroyed{mtx_client_destroyed};
        client_destroyed.store(true, std::memory_order_release);
        cv_client_destroyed.notify_one();
    };

    const auto connecting_server_thread =
        [this, &client_destroyed, &cv_client_destroyed, &mtx_client_destroyed, kWaitTimeout]() {
            if (client_destroyed.load(std::memory_order_acquire))
            {
                return;
            }

            const auto esc =
                DisabledServerConnector::Enable(connector_factory.CreateServerConnector(CreateServerCallbacks()));

            std::unique_lock<std::mutex> lock_destroyed{mtx_client_destroyed};
            static_cast<void>(cv_client_destroyed.wait_for(lock_destroyed, kWaitTimeout, [&client_destroyed]() {
                return client_destroyed.load(std::memory_order_acquire);
            }));
        };

    MultiThreadedTestTemplate({client_thread, connecting_server_thread}, [&on_state_change_vars]() {
        return on_state_change_vars.num_connected.load() > kNumConnectionLimit;
    });
}

}  // namespace
}  // namespace score::socom
