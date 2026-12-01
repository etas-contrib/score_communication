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
#ifndef SCORE_SOCOM_TEST_FRAMEWORK_CONNECTOR_FACTORY_H
#define SCORE_SOCOM_TEST_FRAMEWORK_CONNECTOR_FACTORY_H

#include "score/socom/client_connector.h"
#include "score/socom/runtime.h"
#include "score/socom/server_connector.h"
#include "score/socom/service_interface_definition.h"
#include "score/socom/socom_mocks.h"
#include "score/socom/utilities.h"

#include <cstddef>

namespace score::socom
{

class ConnectorFactory
{
  public:
    ConnectorFactory(ServerServiceInterfaceDefinition configuration, ServiceInstance instance);

    ConnectorFactory(const ServiceInterfaceIdentifier& sif,
                     NumOfMethods num_methods,
                     NumOfEvents num_events,
                     ServiceInstance instance);

    ConnectorFactory(const ConnectorFactory& con_fac);

    ConnectorFactory(ConnectorFactory&&) noexcept = default;

    ~ConnectorFactory() = default;

    ConnectorFactory& operator=(const ConnectorFactory&) = delete;
    ConnectorFactory& operator=(ConnectorFactory&&) = delete;

    DisabledServerConnector::Uptr CreateServerConnector(OptionalReference<ServerConnectorCallbacksMock> sc_callbacks);

    DisabledServerConnector::Uptr CreateServerConnector(DisabledServerConnector::Callbacks sc_callbacks);

    ::score::Result<DisabledServerConnector::Uptr> CreateServerConnectorWithResult(
        DisabledServerConnector::Callbacks sc_callbacks);

    ::score::Result<DisabledServerConnector::Uptr> CreateServerConnectorWithResult(
        OptionalReference<ServerConnectorCallbacksMock> sc_callbacks);

    DisabledServerConnector::Uptr CreateServerConnector(const ServerServiceInterfaceDefinition& configuration,
                                                        const ServiceInstance& instance,
                                                        OptionalReference<ServerConnectorCallbacksMock> sc_callbacks);

    EnabledServerConnector::Uptr CreateAndEnable(OptionalReference<ServerConnectorCallbacksMock> sc_callbacks);

    EnabledServerConnector::Uptr CreateAndEnable(const ServerServiceInterfaceDefinition& configuration,
                                                 const ServiceInstance& instance,
                                                 OptionalReference<ServerConnectorCallbacksMock> sc_callbacks);

    ClientConnector::Uptr CreateClientConnector(OptionalReference<ClientConnectorCallbacksMock> cc_callbacks);

    ClientConnector::Uptr CreateClientConnector(ClientConnector::Callbacks cc_callbacks);

    ClientConnector::Uptr CreateClientConnector(const ServiceInterfaceDefinition& configuration,
                                                const ServiceInstance& instance,
                                                OptionalReference<ClientConnectorCallbacksMock> cc_callbacks);

    ::score::Result<ClientConnector::Uptr> CreateClientConnectorWithResult(
        const ServiceInterfaceDefinition& configuration,
        const ServiceInstance& instance,
        OptionalReference<ClientConnectorCallbacksMock> cc_callbacks);

    ::score::Result<ClientConnector::Uptr> CreateClientConnectorWithResult(
        const ServiceInterfaceDefinition& configuration,
        const ServiceInstance& instance,
        ClientConnector::Callbacks cc_callbacks);

    ClientConnector::Uptr CreateAndConnect(OptionalReference<ClientConnectorCallbacksMock> cc_callbacks);

    ClientConnector::Uptr CreateAndConnect(const ServiceInterfaceDefinition& configuration,
                                           const ServiceInstance& instance,
                                           OptionalReference<ClientConnectorCallbacksMock> cc_callbacks);

    [[nodiscard]] const ServerServiceInterfaceDefinition& GetConfiguration() const;

    [[nodiscard]] const ServiceInstance& GetInstance() const;

    [[nodiscard]] std::size_t GetNumMethods() const noexcept;

    [[nodiscard]] std::size_t GetNumEvents() const noexcept;

  private:
    Runtime& GetRuntime();

    Runtime::Uptr runtime_;
    ServerServiceInterfaceDefinition configuration_;
    ServiceInstance instance_;
};

}  // namespace score::socom

#endif  // SCORE_SOCOM_TEST_FRAMEWORK_CONNECTOR_FACTORY_H
