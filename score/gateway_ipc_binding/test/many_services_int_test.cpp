/********************************************************************************
 * Copyright (c) 2026 Contributors to the Eclipse Foundation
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

#include "score/gateway_ipc_binding/test/test_fixtures.h"
#include "score/gateway_ipc_binding/test/util.h"
#include "score/socom/runtime.h"
#include "score/socom/server_connector.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <cstdint>
#include <future>
#include <memory>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace score::gateway_ipc_binding
{
namespace
{

using ::testing::_;
using ::testing::Values;

enum class ServiceVariant : std::uint8_t
{
    kAlpha = 1U << 0U,
    kBeta = 1U << 1U,
    kGamma = 1U << 2U,
};

constexpr ServiceVariant operator|(const ServiceVariant lhs, const ServiceVariant rhs) noexcept
{
    return static_cast<ServiceVariant>(static_cast<std::uint8_t>(lhs) | static_cast<std::uint8_t>(rhs));
}

constexpr bool HasVariant(const ServiceVariant mask, const ServiceVariant flag) noexcept
{
    return (static_cast<std::uint8_t>(mask) & static_cast<std::uint8_t>(flag)) != 0U;
}

void ExpectConnection(ClientConnectorWithCallbacks& client,
                      const ServiceVariant client_type,
                      const ServiceVariant configured_type,
                      const socom::ServerServiceInterfaceDefinition& config)
{
    if (HasVariant(client_type, configured_type))
    {
        client.ExpectClientConnected(config);
    }
    else
    {
        EXPECT_CALL(client.mock_service_state_change_cb, Call(_, _, _)).Times(0);
        client.client_connected_promise.set_value();
    }
}

std::unique_ptr<ServerConnectorWithCallbacks> CreateServerConnector(
    socom::Runtime& server_runtime,
    const ServiceVariant server_type,
    const ServiceVariant configured_type,
    const socom::ServerServiceInterfaceDefinition& config,
    const socom::ServiceInstance& instance)
{
    if (HasVariant(server_type, configured_type))
    {
        return std::make_unique<ServerConnectorWithCallbacks>(server_runtime, config, instance);
    }
    return nullptr;
}

void SubscribeEventIfConfigured(ClientConnectorWithCallbacks& client,
                                const ServiceVariant client_type,
                                const ServiceVariant configured_type,
                                ServerConnectorWithCallbacks& server,
                                const EventId& event_id)
{
    if (HasVariant(client_type, configured_type))
    {
        client.SubscribeEvent(server.mock_event_subscription_change_cb, event_id);
    }
}

void SendEventUpdateIfConfigured(ServerConnectorWithCallbacks& server,
                                 const ServiceVariant client_type,
                                 const ServiceVariant configured_type,
                                 const EventId& event_id,
                                 ClientConnectorWithCallbacks& client)
{
    if (!HasVariant(client_type, configured_type))
    {
        return;
    }
    auto payload = CreatePayload(*server.connector, event_id, kExpectedPayload);

    std::promise<void> event_received_promise;
    EXPECT_CALL(client.mock_event_update_cb, Call(_, event_id, _))
        .Times(1)
        .WillOnce([&event_received_promise](const auto&, auto, auto) {
            event_received_promise.set_value();
        });

    const auto update_result = server.connector->UpdateEvent(event_id, std::move(payload));
    ASSERT_TRUE(update_result);
    EXPECT_EQ(event_received_promise.get_future().wait_for(kVeryLongTimeout), std::future_status::ready);
}

using ManyServicesTestParameter = std::tuple<ServiceVariant, ServiceVariant>;

ManyServicesTestParameter MakeVariantPair(const ServiceVariant client_variant, const ServiceVariant server_variant)
{
    return std::make_tuple(client_variant, server_variant);
}

std::string ManyServicesTestName(const testing::TestParamInfo<ManyServicesTestParameter>& param)
{
    return "MwCom_" + std::to_string(param.index);
}

class GatewayIpcBindingManyServicesIntegrationTest : public GatewayIpcBindingUnconnectedIntegrationTest
{
  protected:
    const socom::ServiceInterfaceIdentifier service_interface_alpha{
        std::string{"bridged_com.test.service.alpha"},
        {1, 0},
    };
    const socom::ServiceInterfaceIdentifier service_interface_beta{
        std::string{"bridged_com.test.service.beta"},
        {1, 0},
    };
    const socom::ServiceInterfaceIdentifier service_interface_gamma{
        std::string{"bridged_com.test.service.gamma"},
        {1, 0},
    };
    const socom::ServiceInstance many_services_instance{"1", utils::string_registry::LiteralTag{}};

    const socom::ServerServiceInterfaceDefinition server_config_alpha{
        service_interface_alpha,
        socom::ToNumOfMethods(0),
        socom::ToNumOfEvents(1),
    };
    const socom::ServerServiceInterfaceDefinition server_config_beta{
        service_interface_beta,
        socom::ToNumOfMethods(0),
        socom::ToNumOfEvents(2),
    };
    const socom::ServerServiceInterfaceDefinition server_config_gamma{
        service_interface_gamma,
        socom::ToNumOfMethods(0),
        socom::ToNumOfEvents(3),
    };

    const SharedMemoryMetadata server_metadata_alpha{512U, 4U};
    const SharedMemoryMetadata server_metadata_beta{640U, 4U};
    const SharedMemoryMetadata server_metadata_gamma{768U, 4U};

    const mw_com::ServiceConfigs mw_com_consumer_services = MakeMwComServices(mw_com::Role::kConsumer);
    const mw_com::ServiceConfigs mw_com_provider_services = MakeMwComServices(mw_com::Role::kProvider);

    mw_com::ServiceConfigs MakeMwComServices(const mw_com::Role role) const
    {
        mw_com::ServiceConfigs services;
        auto add_service = [this, &services, role](const auto& iface,
                                                   const auto& metadata,
                                                   std::string instance_specifier,
                                                   const std::uint16_t service_id,
                                                   const std::uint16_t event_count) {
            std::vector<mw_com::EventConfig> events;
            events.reserve(event_count);
            for (std::uint16_t event_index = 0U; event_index < event_count; ++event_index)
            {
                events.push_back({
                    "event_" + std::to_string(event_index),
                    static_cast<mw_com::MwComEventId>(event_index + 1U),
                    metadata.slot_size,
                });
            }
            services.push_back({
                iface,
                many_services_instance,
                std::move(instance_specifier),
                service_id,
                1U,
                role,
                std::move(events),
                metadata.slot_count,
            });
        };

        add_service(service_interface_alpha, server_metadata_alpha, "bridged_ipc/many_services_alpha", 6403U, 1U);
        add_service(service_interface_beta, server_metadata_beta, "bridged_ipc/many_services_beta", 6404U, 2U);
        add_service(service_interface_gamma, server_metadata_gamma, "bridged_ipc/many_services_gamma", 6405U, 3U);
        return services;
    }
};

// NOLINTNEXTLINE(fuchsia-multiple-inheritance): GoogleTest parameterized fixture pattern requires WithParamInterface
class GatewayIpcBindingManyServicesParamIntegrationTest : public GatewayIpcBindingManyServicesIntegrationTest,
                                                          public testing::WithParamInterface<ManyServicesTestParameter>
{
  protected:
    const ServiceVariant client_type = std::get<0>(GetParam());
    const ServiceVariant server_type = std::get<1>(GetParam());

    void SetUp() override
    {
        client = CreateMwComClient(*runtime_client, "someipd/daemon_many_services", mw_com_consumer_services);
        server = CreateMwComServer(*runtime_server, "someipd/daemon_many_services", mw_com_provider_services);

        ASSERT_NE(client, nullptr);
        ASSERT_NE(server, nullptr);
        const auto start_result = server->Start();
        ASSERT_TRUE(start_result);
        EXPECT_TRUE(WaitOnConnectionState(*client, ConnectionState::kConnected, kVeryLongTimeout));
    }
};

INSTANTIATE_TEST_SUITE_P(,
                         GatewayIpcBindingManyServicesParamIntegrationTest,
                         Values(MakeVariantPair(ServiceVariant::kAlpha, ServiceVariant::kAlpha),
                                MakeVariantPair(ServiceVariant::kBeta, ServiceVariant::kBeta),
                                MakeVariantPair(ServiceVariant::kGamma, ServiceVariant::kGamma),
                                MakeVariantPair(ServiceVariant::kAlpha | ServiceVariant::kBeta,
                                                ServiceVariant::kAlpha | ServiceVariant::kBeta),
                                MakeVariantPair(ServiceVariant::kAlpha | ServiceVariant::kGamma,
                                                ServiceVariant::kAlpha | ServiceVariant::kGamma),
                                MakeVariantPair(ServiceVariant::kBeta | ServiceVariant::kGamma,
                                                ServiceVariant::kBeta | ServiceVariant::kGamma),
                                MakeVariantPair(ServiceVariant::kAlpha | ServiceVariant::kBeta | ServiceVariant::kGamma,
                                                ServiceVariant::kAlpha | ServiceVariant::kBeta |
                                                    ServiceVariant::kGamma)),
                         ManyServicesTestName);

TEST_P(GatewayIpcBindingManyServicesParamIntegrationTest, ClientsConnectToService)
{
    ClientConnectorWithCallbacks alpha_observer;
    ClientConnectorWithCallbacks beta_observer;
    ClientConnectorWithCallbacks gamma_observer;

    ExpectConnection(alpha_observer, client_type, ServiceVariant::kAlpha, server_config_alpha);
    ExpectConnection(beta_observer, client_type, ServiceVariant::kBeta, server_config_beta);
    ExpectConnection(gamma_observer, client_type, ServiceVariant::kGamma, server_config_gamma);

    alpha_observer.CreateConnector(*runtime_client, server_config_alpha, many_services_instance);
    beta_observer.CreateConnector(*runtime_client, server_config_beta, many_services_instance);
    gamma_observer.CreateConnector(*runtime_client, server_config_gamma, many_services_instance);

    auto alpha_server_connector = CreateServerConnector(
        *runtime_server, server_type, ServiceVariant::kAlpha, server_config_alpha, many_services_instance);
    auto beta_server_connector = CreateServerConnector(
        *runtime_server, server_type, ServiceVariant::kBeta, server_config_beta, many_services_instance);
    auto gamma_server_connector = CreateServerConnector(
        *runtime_server, server_type, ServiceVariant::kGamma, server_config_gamma, many_services_instance);

    EXPECT_EQ(alpha_observer.client_connected_promise.get_future().wait_for(kVeryLongTimeout),
              std::future_status::ready);
    EXPECT_EQ(beta_observer.client_connected_promise.get_future().wait_for(kVeryLongTimeout),
              std::future_status::ready);
    EXPECT_EQ(gamma_observer.client_connected_promise.get_future().wait_for(kVeryLongTimeout),
              std::future_status::ready);
}

TEST_P(GatewayIpcBindingManyServicesParamIntegrationTest, ServerSendsEventUpdateToSubscribedClients)
{
    ServerConnectorWithCallbacks alpha_server_connector(*runtime_server, server_config_alpha, many_services_instance);
    ServerConnectorWithCallbacks beta_server_connector(*runtime_server, server_config_beta, many_services_instance);
    ServerConnectorWithCallbacks gamma_server_connector(*runtime_server, server_config_gamma, many_services_instance);

    ClientConnectorWithCallbacks alpha_observer(*runtime_client, server_config_alpha, many_services_instance);
    ClientConnectorWithCallbacks beta_observer(*runtime_client, server_config_beta, many_services_instance);
    ClientConnectorWithCallbacks gamma_observer(*runtime_client, server_config_gamma, many_services_instance);

    SubscribeEventIfConfigured(alpha_observer, client_type, ServiceVariant::kAlpha, alpha_server_connector, event_id);
    SubscribeEventIfConfigured(beta_observer, client_type, ServiceVariant::kBeta, beta_server_connector, event_id);
    SubscribeEventIfConfigured(gamma_observer, client_type, ServiceVariant::kGamma, gamma_server_connector, event_id);

    SendEventUpdateIfConfigured(alpha_server_connector, server_type, ServiceVariant::kAlpha, event_id, alpha_observer);
    SendEventUpdateIfConfigured(beta_server_connector, server_type, ServiceVariant::kBeta, event_id, beta_observer);
    SendEventUpdateIfConfigured(gamma_server_connector, server_type, ServiceVariant::kGamma, event_id, gamma_observer);
}

}  // namespace
}  // namespace score::gateway_ipc_binding
