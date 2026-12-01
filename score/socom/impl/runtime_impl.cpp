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
#include "score/socom/impl/runtime_impl.h"

#include "score/mw/log/logging.h"
#include "score/socom/client_connector.h"
#include "score/socom/final_action.h"
#include "score/socom/impl/client_connector_impl.h"
#include "score/socom/impl/server_connector_impl.h"
#include "score/socom/server_connector.h"
#include "score/socom/service_interface_identifier.h"

#include <score/assert.hpp>

#include <iterator>
#include <memory>
#include <mutex>
#include <utility>

namespace score::socom
{
namespace
{

class FinalActionRegistration final : public IRegistration
{
  public:
    explicit FinalActionRegistration(FinalAction final_action) : final_action_{std::move(final_action)} {}

  private:
    FinalAction final_action_;
};

bool IsMinorVersionCompatible(const ServiceInterfaceIdentifier& server, const ServiceInterfaceIdentifier& client)
{
    return client.version.minor <= server.version.minor;
}

bool IsInterfaceCompatible(const ServiceInterfaceIdentifier& server, const ServiceInterfaceIdentifier& client)
{
    return (server.id == client.id) && (server.version.major == client.version.major) &&
           IsMinorVersionCompatible(server, client);
}

bool IsValid(const ClientConnector::Callbacks& callbacks)
{
    return !callbacks.on_service_state_change.empty() && !callbacks.on_event_update.empty() &&
           !callbacks.on_event_requested_update.empty() && !callbacks.on_event_payload_allocate.empty();
}

bool IsValid(const DisabledServerConnector::Callbacks& callbacks)
{
    return !callbacks.on_method_call.empty() && !callbacks.on_event_update_request.empty() &&
           !callbacks.on_event_subscription_change.empty() && !callbacks.on_method_call_payload_allocate.empty();
}

}  // namespace

ServiceDatabase::ServiceDatabase(std::mutex& runtime_mutex) : runtime_mutex_{runtime_mutex} {}

ServiceRecord& ServiceDatabase::GetRecord(const ServiceInterfaceIdentifier& interface, const ServiceInstance& instance)
{
    auto it_interface = service_records_.find(interface);
    if (it_interface == std::end(service_records_))
    {
        it_interface = service_records_.emplace(interface, ServiceInstances{}).first;
    }

    auto& record = it_interface->second.emplace(instance, ServiceRecord{runtime_mutex_}).first->second;
    return record;
}

ServiceRecord::ServiceRecord(std::mutex& runtime_mutex) : runtime_mutex_{runtime_mutex} {}

ServiceRecord::ServerRegistration ServiceRecord::RegisterServerConnector(const ServiceInterfaceIdentifier& interface,
                                                                         ServerConnectorImpl::ListenEndpoint connector)
{
    SCORE_LANGUAGE_FUTURECPP_ASSERT(!server_.has_value());

    server_.emplace(InterfacedServer{interface, std::move(connector)});
    auto final_action = [this]() {
        const std::lock_guard<std::mutex> lock{runtime_mutex_};
        server_.reset();
    };

    return ServerRegistration{std::make_unique<FinalActionRegistration>(FinalAction{std::move(final_action)}), client_};
}

Result<ServiceRecord::ClientRegistration> ServiceRecord::RegisterClientConnector(
    const ServiceInterfaceIdentifier& interface,
    ClientConnectorImpl::ServerIndication on_server_update)
{
    if (client_.has_value())
    {
        return MakeUnexpected(ConstructionError::kDuplicateClient);
    }
    client_.emplace(InterfacedClient{interface, std::move(on_server_update)});

    auto remove_from_registry = [this]() {
        const std::lock_guard<std::mutex> lock{runtime_mutex_};
        client_.reset();
    };

    return ClientRegistration{std::make_unique<FinalActionRegistration>(FinalAction{std::move(remove_from_registry)}),
                              server_};
}

Result<ClientConnector::Uptr> RuntimeImpl::MakeClientConnector(ServiceInterfaceDefinition configuration,
                                                               ServiceInstance instance,
                                                               ClientConnector::Callbacks callbacks) noexcept
{
    if (!IsValid(callbacks))
    {
        return MakeUnexpected(ConstructionError::kCallbackMissing);
    }

    auto client_connector =
        std::make_unique<ClientConnectorImpl>(std::move(configuration), instance, std::move(callbacks));

    auto registration = RegisterConnector(client_connector->GetConfiguration(),
                                          client_connector->GetServiceInstance(),
                                          client_connector->MakeOnServerUpdateCallback());

    if (!registration)
    {
        return Unexpected{registration.error()};
    }

    client_connector->SetRegistration(std::move(*registration));

    return Result<ClientConnector::Uptr>{std::move(client_connector)};
}

Result<DisabledServerConnector::Uptr> RuntimeImpl::MakeServerConnector(
    ServerServiceInterfaceDefinition configuration,
    ServiceInstance instance,
    DisabledServerConnector::Callbacks callbacks) noexcept
{
    const ServiceInstanceIdentifier identifier{configuration.GetInterface(), instance};

    if (!IsValid(callbacks))
    {
        return MakeUnexpected(ConstructionError::kCallbackMissing);
    }

    {
        const std::lock_guard<std::mutex> lock(service_identifiers_->mutex);
        if (!service_identifiers_->data.insert(identifier).second)
        {
            return MakeUnexpected(ConstructionError::kDuplicateService);
        }
    }

    FinalAction final_action{[identifier, identifiers = std::weak_ptr<ServiceIdentifiers>{service_identifiers_}]() {
        const auto locked_identifiers = identifiers.lock();
        if (locked_identifiers != nullptr)
        {
            const std::lock_guard<std::mutex> lock(locked_identifiers->mutex);
            locked_identifiers->data.erase(identifier);
        }
    }};

    return Result<DisabledServerConnector::Uptr>{std::make_unique<ServerConnectorImpl>(
        *this, std::move(configuration), instance, std::move(callbacks), std::move(final_action))};
}

Result<Registration> RuntimeImpl::RegisterConnector(const ServiceInterfaceDefinition& configuration,
                                                    const ServiceInstance& instance,
                                                    const ClientConnectorImpl::ServerIndication& on_server_update)
{
    std::unique_lock<std::mutex> lock{runtime_mutex_};
    auto& sii_record = database_.GetRecord(configuration.interface, instance);
    auto result = sii_record.RegisterClientConnector(configuration.interface, on_server_update);
    lock.unlock();

    if (!result)
    {
        return Unexpected{result.error()};
    }

    if (result->current_server.has_value())
    {
        if (IsMinorVersionCompatible(result->current_server->interface, configuration.interface))
        {
            SCORE_LANGUAGE_FUTURECPP_ASSERT(
                IsInterfaceCompatible(result->current_server->interface, configuration.interface));
            on_server_update(result->current_server->endpoint);
        }
        else
        {
            score::mw::log::LogError() << "SOCom error: Bind client to server - minor version incompatible:"
                                       << " client=" << configuration.interface.id.StringView()
                                       << ", server=" << result->current_server->interface.id.StringView()
                                       << ", instance=" << instance.id.StringView();
        }
    }

    return std::move(result->registration);
}

Registration RuntimeImpl::RegisterConnector(const ServiceInterfaceIdentifier& interface,
                                            const ServiceInstance& instance,
                                            ServerConnectorImpl::ListenEndpoint endpoint)
{
    std::unique_lock<std::mutex> lock{runtime_mutex_};
    auto& sii_record = database_.GetRecord(interface, instance);
    auto result = sii_record.RegisterServerConnector(interface, endpoint);
    lock.unlock();

    const auto connect_client = [&endpoint, &interface, &instance](const auto& client) {
        if (IsMinorVersionCompatible(interface, client.interface))
        {
            SCORE_LANGUAGE_FUTURECPP_ASSERT(IsInterfaceCompatible(interface, client.interface));
            client.indication(endpoint);
        }
        else
        {
            score::mw::log::LogError() << "SOCom error: Bind client to server - minor version incompatible:"
                                       << " client=" << client.interface.id.StringView()
                                       << ", server=" << interface.id.StringView()
                                       << ", instance=" << instance.id.StringView();
        }
    };

    if (result.current_client.has_value())
    {
        connect_client(*result.current_client);
    }

    return std::move(result.registration);
}

}  // namespace score::socom
