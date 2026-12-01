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
#include "score/socom/connector_factory.h"

#include "score/socom/utilities.h"

#include <gtest/gtest.h>

#include <atomic>
#include <utility>

namespace score::socom
{
namespace
{

using ::testing::_;
using ::testing::Assign;
using ::testing::DoAll;

}  // namespace

ConnectorFactory::ConnectorFactory(ServerServiceInterfaceDefinition configuration, ServiceInstance instance)
    : runtime_{CreateRuntime()}, configuration_{std::move(configuration)}, instance_{instance}
{
}

ConnectorFactory::ConnectorFactory(const ServiceInterfaceIdentifier& sif,
                                   const NumOfMethods num_methods,
                                   const NumOfEvents num_events,
                                   ServiceInstance instance)
    : ConnectorFactory{ServerServiceInterfaceDefinition{sif, num_methods, num_events}, instance}
{
}

ConnectorFactory::ConnectorFactory(const ConnectorFactory& con_fac)
    : runtime_{CreateRuntime()}, configuration_{con_fac.GetConfiguration()}, instance_{con_fac.GetInstance()}
{
}

Runtime& ConnectorFactory::GetRuntime()
{
    return *runtime_;
}

DisabledServerConnector::Uptr ConnectorFactory::CreateServerConnector(
    OptionalReference<ServerConnectorCallbacksMock> sc_callbacks)
{
    return CreateServerConnector(configuration_, instance_, sc_callbacks);
}

DisabledServerConnector::Uptr ConnectorFactory::CreateServerConnector(DisabledServerConnector::Callbacks sc_callbacks)
{
    auto sc = CreateServerConnectorWithResult(std::move(sc_callbacks));
    EXPECT_TRUE(sc);
    return std::move(sc).value();
}

score::Result<DisabledServerConnector::Uptr> ConnectorFactory::CreateServerConnectorWithResult(
    DisabledServerConnector::Callbacks sc_callbacks)
{
    return GetRuntime().MakeServerConnector(configuration_, instance_, std::move(sc_callbacks));
}

score::Result<DisabledServerConnector::Uptr> ConnectorFactory::CreateServerConnectorWithResult(
    OptionalReference<ServerConnectorCallbacksMock> sc_callbacks)
{
    if (sc_callbacks)
    {
        return CreateServerConnectorWithResult(CreateServerCallbacks(*sc_callbacks));
    }

    return CreateServerConnectorWithResult(DisabledServerConnector::Callbacks{});
}

DisabledServerConnector::Uptr ConnectorFactory::CreateServerConnector(
    const ServerServiceInterfaceDefinition& configuration,
    const ServiceInstance& instance,
    OptionalReference<ServerConnectorCallbacksMock> sc_callbacks)
{
    auto callbacks = sc_callbacks ? CreateServerCallbacks(*sc_callbacks) : DisabledServerConnector::Callbacks{};
    auto sc = GetRuntime().MakeServerConnector(configuration, instance, std::move(callbacks));
    EXPECT_TRUE(sc);
    return std::move(sc).value();
}

EnabledServerConnector::Uptr ConnectorFactory::CreateAndEnable(
    OptionalReference<ServerConnectorCallbacksMock> sc_callbacks)
{
    return CreateAndEnable(configuration_, instance_, sc_callbacks);
}

EnabledServerConnector::Uptr ConnectorFactory::CreateAndEnable(
    const ServerServiceInterfaceDefinition& configuration,
    const ServiceInstance& instance,
    OptionalReference<ServerConnectorCallbacksMock> sc_callbacks)
{
    return DisabledServerConnector::Enable(CreateServerConnector(configuration, instance, sc_callbacks));
}

ClientConnector::Uptr ConnectorFactory::CreateClientConnector(
    OptionalReference<ClientConnectorCallbacksMock> cc_callbacks)
{
    return CreateClientConnector(configuration_, instance_, cc_callbacks);
}

ClientConnector::Uptr ConnectorFactory::CreateClientConnector(ClientConnector::Callbacks cc_callbacks)
{
    auto cc = GetRuntime().MakeClientConnector(configuration_, instance_, std::move(cc_callbacks));
    EXPECT_TRUE(cc);
    return std::move(cc).value();
}

ClientConnector::Uptr ConnectorFactory::CreateClientConnector(
    const ServiceInterfaceDefinition& configuration,
    const ServiceInstance& instance,
    OptionalReference<ClientConnectorCallbacksMock> cc_callbacks)
{
    auto cc = CreateClientConnectorWithResult(configuration, instance, cc_callbacks);
    EXPECT_TRUE(cc);
    return std::move(cc).value();
}

score::Result<ClientConnector::Uptr> ConnectorFactory::CreateClientConnectorWithResult(
    const ServiceInterfaceDefinition& configuration,
    const ServiceInstance& instance,
    OptionalReference<ClientConnectorCallbacksMock> cc_callbacks)
{
    if (cc_callbacks)
    {
        return CreateClientConnectorWithResult(configuration, instance, CreateClientCallbacks(*cc_callbacks));
    }

    return CreateClientConnectorWithResult(configuration, instance, ClientConnector::Callbacks{});
}

score::Result<ClientConnector::Uptr> ConnectorFactory::CreateClientConnectorWithResult(
    const ServiceInterfaceDefinition& configuration,
    const ServiceInstance& instance,
    ClientConnector::Callbacks cc_callbacks)
{
    return GetRuntime().MakeClientConnector(configuration, instance, std::move(cc_callbacks));
}

ClientConnector::Uptr ConnectorFactory::CreateAndConnect(OptionalReference<ClientConnectorCallbacksMock> cc_callbacks)
{
    return CreateAndConnect(configuration_, instance_, cc_callbacks);
}

ClientConnector::Uptr ConnectorFactory::CreateAndConnect(const ServiceInterfaceDefinition& configuration,
                                                         const ServiceInstance& instance,
                                                         OptionalReference<ClientConnectorCallbacksMock> cc_callbacks)
{
    std::atomic<bool> client_available{!static_cast<bool>(cc_callbacks)};
    const ClientConnector* available_connector = nullptr;
    if (cc_callbacks)
    {
        EXPECT_CALL(*cc_callbacks, OnServiceStateChange(_, ServiceState::kAvailable, _))
            .WillOnce(DoAll(
                [&available_connector](const auto& cc, auto /*service_state*/, const auto& /*configuration*/) {
                    available_connector = &cc;
                },
                Assign(&client_available, true)));
    }
    auto cc = CreateClientConnector(configuration, instance, cc_callbacks);

    WaitForAtomics(client_available);
    if (cc_callbacks)
    {
        EXPECT_NE(available_connector, nullptr);
        EXPECT_EQ(available_connector, cc.get());
    }

    return cc;
}

const ServerServiceInterfaceDefinition& ConnectorFactory::GetConfiguration() const
{
    return configuration_;
}

const ServiceInstance& ConnectorFactory::GetInstance() const
{
    return instance_;
}

std::size_t ConnectorFactory::GetNumMethods() const noexcept
{
    return configuration_.GetNumMethods();
}

std::size_t ConnectorFactory::GetNumEvents() const noexcept
{
    return configuration_.GetNumEvents();
}

}  // namespace score::socom
