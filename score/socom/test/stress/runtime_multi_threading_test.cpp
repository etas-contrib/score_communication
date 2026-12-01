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
#include "score/socom/single_connection_test_fixture.h"

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

namespace score::socom
{
namespace
{

using ::testing::_;
using ::testing::AnyNumber;
using ::testing::Assign;

struct StateData
{
    std::mutex mutex;
    std::optional<ServiceState> old_state;
    bool not_available{false};
    bool available{false};

    void CheckStateMachine(const ServiceState& state) const
    {
        if (!old_state.has_value())
        {
            return;
        }

        EXPECT_TRUE((ServiceState::kNotAvailable != *old_state) || (ServiceState::kAvailable == state) ||
                    (ServiceState::kNotAvailable == state))
            << "old_state == " << *old_state << ", state == " << state;
        EXPECT_TRUE((ServiceState::kAvailable != *old_state) || (ServiceState::kNotAvailable == state))
            << "old_state == " << *old_state << ", state == " << state;
    }

    bool UpdateReachedStates(const ServiceState& state)
    {
        old_state = state;
        not_available = not_available || (ServiceState::kNotAvailable == state);
        available = available || (ServiceState::kAvailable == state);
        return not_available && available;
    }
};

class ClientToConnect
{
  public:
    using CallbackCreator = std::function<ServiceStateChangeCallback()>;

    ClientToConnect()
    {
        EXPECT_CALL(state_change_mock_, Call(_, _, _))
            .Times(AnyNumber())
            .WillRepeatedly(Assign(&client_connected_, true));
    }

    void Reset()
    {
        client_connected_ = false;
    }

    [[nodiscard]] bool IsSatisfied() const
    {
        return client_connected_.load();
    }

    LoopFunction CreateThreadFunction(ConnectorFactory& factory)
    {
        return CreateThreadFunction(factory, factory.GetConfiguration(), factory.GetInstance());
    }

    LoopFunction CreateThreadFunction(ConnectorFactory& factory, CallbackCreator cbcrtr)
    {
        Reset();
        return [&factory, cbcrtr = std::move(cbcrtr)]() {
            const ClientData client{factory, ClientData::NoConnectHelper::kMightConnect, cbcrtr()};
            static_cast<void>(client);
        };
    }

    LoopFunction CreateThreadFunction(ConnectorFactory& factory,
                                      const ServerServiceInterfaceDefinition& configuration,
                                      const ServiceInstance& instance)
    {
        Reset();
        return [this, &factory, &configuration, &instance]() {
            const ClientData client{factory,
                                    ClientData::NoConnectHelper::kMightConnect,
                                    configuration,
                                    instance,
                                    state_change_mock_.AsFunction()};
            static_cast<void>(client);
        };
    }

    ServiceStateChangeCallback CreateCallback()
    {
        return [this, data = std::make_shared<StateData>()](const auto& /*cc*/, auto state, const auto& /*conf*/) {
            const std::lock_guard<std::mutex> lock{data->mutex};
            data->CheckStateMachine(state);
            client_connected_ = data->UpdateReachedStates(state);
        };
    }

    CallbackCreator CreateCallbackCreator()
    {
        return [this]() {
            return CreateCallback();
        };
    }

  private:
    std::atomic<bool> client_connected_{false};
    ServiceStateChangeCallbackMock state_change_mock_;
};

class RuntimeMultiThreadingTest : public SingleConnectionTest
{
  protected:
    const std::vector<ServiceInstance> input_find_result{
        ServiceInstance{"first instance", utils::string_registry::LiteralTag{}},
        ServiceInstance{"second instance", utils::string_registry::LiteralTag{}},
        connector_factory.GetInstance()};

    LoopFunction CreateServersThreadMain()
    {
        return [this]() {
            const ServerData server{connector_factory};
            static_cast<void>(server);
        };
    }
};

TEST_F(RuntimeMultiThreadingTest, CreationOfServerAndClientConnectorsHasNoRaceCondition)
{
    ClientToConnect client;

    const auto start_clients = client.CreateThreadFunction(connector_factory);

    MultiThreadedTestTemplate({CreateServersThreadMain(), start_clients}, [&client]() {
        return client.IsSatisfied();
    });
}

TEST_F(RuntimeMultiThreadingTest, CreationOfServerAndClientConnectorsCallsCallbacksInCorrectOrder)
{
    ClientToConnect client;

    const auto start_clients = client.CreateThreadFunction(connector_factory, client.CreateCallbackCreator());

    MultiThreadedTestTemplate({CreateServersThreadMain(), start_clients}, [&client]() {
        return client.IsSatisfied();
    });
}

}  // namespace
}  // namespace score::socom
