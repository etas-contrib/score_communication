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
#ifndef SCORE_SOCOM_IMPL_RUNTIME_IMPL_H
#define SCORE_SOCOM_IMPL_RUNTIME_IMPL_H

#include "score/socom/impl/client_connector_impl.h"
#include "score/socom/impl/runtime_registration.h"
#include "score/socom/impl/server_connector_impl.h"
#include "score/socom/impl/service_identifier.h"
#include "score/socom/runtime.h"
#include "score/socom/service_interface_definition.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <unordered_map>

namespace score::socom
{

using ClientConnectorImpl = client_connector::Impl;
using ServerConnectorImpl = server_connector::Impl;

template <typename T>
struct MutexedVariable
{
    std::mutex mutex;
    T data{};
};

using ServiceIdentifiers = MutexedVariable<std::set<ServiceInstanceIdentifier>>;

class ServiceRecord
{
  public:
    struct InterfacedServer
    {
        ServiceInterfaceIdentifier interface;
        ServerConnectorImpl::ListenEndpoint endpoint;
    };

    struct InterfacedClient
    {
        ServiceInterfaceIdentifier interface;
        ClientConnectorImpl::ServerIndication indication;
    };

    using Server = std::optional<InterfacedServer>;
    using Client = std::optional<InterfacedClient>;

    struct ServerRegistration
    {
        Registration registration;
        Client current_client;
    };

    struct ClientRegistration
    {
        Registration registration;
        Server current_server;
    };

    explicit ServiceRecord(std::mutex& runtime_mutex);

    ServerRegistration RegisterServerConnector(const ServiceInterfaceIdentifier& interface,
                                               ServerConnectorImpl::ListenEndpoint connector);

    Result<ClientRegistration> RegisterClientConnector(const ServiceInterfaceIdentifier& interface,
                                                       ClientConnectorImpl::ServerIndication on_server_update);

  private:
    std::mutex& runtime_mutex_;
    Server server_;
    Client client_;
};

class ServiceDatabase
{
  public:
    explicit ServiceDatabase(std::mutex& runtime_mutex);

    ServiceRecord& GetRecord(const ServiceInterfaceIdentifier& interface, const ServiceInstance& instance);

  private:
    struct MinorVersionIgnoringKeyEqual
    {
        bool operator()(const ServiceInterfaceIdentifier& lhs, const ServiceInterfaceIdentifier& rhs) const noexcept
        {
            return (lhs.id == rhs.id) && (lhs.version.major == rhs.version.major);
        }
    };

    struct MinorVersionIgnoringHash
    {
        std::size_t operator()(const ServiceInterfaceIdentifier& sii) const noexcept
        {
            const auto id_hash = std::hash<utils::string_registry::RegistryStringView>{}(sii.id);
            const auto major_hash = std::hash<std::uint16_t>{}(sii.version.major);
            return id_hash ^ (major_hash << 1U);
        }
    };

    using ServiceInstances = std::unordered_map<ServiceInstance, ServiceRecord>;
    using ServiceInterfaces = std::unordered_map<ServiceInterfaceIdentifier,
                                                 ServiceInstances,
                                                 MinorVersionIgnoringHash,
                                                 MinorVersionIgnoringKeyEqual>;

    std::mutex& runtime_mutex_;
    ServiceInterfaces service_records_;
};

class RuntimeImpl final : public Runtime
{
  public:
    Result<ClientConnector::Uptr> MakeClientConnector(ServiceInterfaceDefinition configuration,
                                                      ServiceInstance instance,
                                                      ClientConnector::Callbacks callbacks) noexcept override;

    Result<DisabledServerConnector::Uptr> MakeServerConnector(
        ServerServiceInterfaceDefinition configuration,
        ServiceInstance instance,
        DisabledServerConnector::Callbacks callbacks) noexcept override;

    Result<Registration> RegisterConnector(const ServiceInterfaceDefinition& configuration,
                                           const ServiceInstance& instance,
                                           const ClientConnectorImpl::ServerIndication& on_server_update);

    Registration RegisterConnector(const ServiceInterfaceIdentifier& interface,
                                   const ServiceInstance& instance,
                                   ServerConnectorImpl::ListenEndpoint endpoint);

  private:
    mutable std::mutex runtime_mutex_{};
    ServiceDatabase database_{runtime_mutex_};

    std::shared_ptr<ServiceIdentifiers> service_identifiers_{std::make_shared<ServiceIdentifiers>()};
};

}  // namespace score::socom

#endif  // SCORE_SOCOM_IMPL_RUNTIME_IMPL_H
