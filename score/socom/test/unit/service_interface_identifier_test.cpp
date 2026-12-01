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
#include "score/socom/service_interface_identifier.h"
#include "score/socom/service_interface_definition.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <string>
#include <string_view>

namespace score::socom
{
namespace
{

using score::utils::string_registry::LiteralTag;
using score::utils::string_registry::StringRegistry;
using ::testing::Test;

class ServiceInterfaceIdentifierTest : public Test
{
  protected:
    static constexpr std::string_view kServiceInterfaceId{"service1"};
    static constexpr std::string_view kServiceInterfaceId2{"service2"};
    const ServiceInterfaceIdentifier::Version service_interface_version{1U, 0U};
    const ServiceInterfaceIdentifier service_interface{kServiceInterfaceId, service_interface_version};
    const ServiceInterfaceIdentifier service_interface_2{kServiceInterfaceId2, service_interface_version};
    std::size_t num_methods{1U};
    std::size_t num_methods_2{2U};
    std::size_t num_events{2U};
    std::size_t num_events_2{3U};

    const ServiceInterfaceDefinition interface_config_1{service_interface,
                                                        ToNumOfMethods(num_methods),
                                                        ToNumOfEvents(num_events)};
    const ServiceInterfaceDefinition interface_config_2{service_interface_2,
                                                        ToNumOfMethods(num_methods),
                                                        ToNumOfEvents(num_events)};
    const ServiceInterfaceDefinition interface_config_3{service_interface,
                                                        ToNumOfMethods(num_methods_2),
                                                        ToNumOfEvents(num_events)};
    const ServiceInterfaceDefinition interface_config_4{service_interface,
                                                        ToNumOfMethods(num_methods),
                                                        ToNumOfEvents(num_events_2)};
};

using ServiceInterfaceConfigurationDeathTest = ServiceInterfaceIdentifierTest;

TEST_F(ServiceInterfaceIdentifierTest, ConfigurationEqual)
{
    ASSERT_TRUE(interface_config_1 == interface_config_1);
    ASSERT_FALSE(interface_config_1 == interface_config_2);
}

TEST_F(ServiceInterfaceIdentifierTest, RegistryStringViewConstructorUsesStringView)
{
    StringRegistry registry;
    const auto registry_string_view = registry.Insert(kServiceInterfaceId).first;

    const auto interface = ServiceInterfaceIdentifier{registry_string_view, service_interface_version};
    EXPECT_EQ(interface.id, registry_string_view);
    EXPECT_EQ(interface.id.Data(), registry_string_view.Data());
}

TEST_F(ServiceInterfaceIdentifierTest, StringConstructorUsesStringView)
{
    const auto interface = ServiceInterfaceIdentifier{std::string{kServiceInterfaceId}, service_interface_version};
    EXPECT_EQ(interface.id.StringView(), kServiceInterfaceId);

    const auto registry_string_view = ServiceIdRegistry().Insert(kServiceInterfaceId).first;
    EXPECT_EQ(interface.id, registry_string_view);
    EXPECT_EQ(interface.id.Data(), registry_string_view.Data());
}

TEST_F(ServiceInterfaceIdentifierTest, StringViewConstructorUsesStringView)
{
    const auto interface = ServiceInterfaceIdentifier{kServiceInterfaceId, service_interface_version};
    EXPECT_EQ(interface.id.StringView(), kServiceInterfaceId);

    const auto registry_string_view = ServiceIdRegistry().Insert(kServiceInterfaceId).first;
    EXPECT_EQ(interface.id, registry_string_view);
    EXPECT_EQ(interface.id.Data(), registry_string_view.Data());
}

TEST_F(ServiceInterfaceIdentifierTest, StringViewLiteralConstructorUsesStringView)
{
    const auto interface = ServiceInterfaceIdentifier{kServiceInterfaceId, LiteralTag{}, service_interface_version};
    EXPECT_EQ(interface.id.StringView(), kServiceInterfaceId);

    const auto registry_string_view = ServiceIdRegistry().Insert(kServiceInterfaceId).first;
    EXPECT_EQ(interface.id, registry_string_view);
    EXPECT_EQ(interface.id.Data(), registry_string_view.Data());
}

TEST_F(ServiceInterfaceConfigurationDeathTest, SameInterfaceDifferentNumMethodsAsserts)
{
    EXPECT_DEATH(static_cast<void>(interface_config_1 == interface_config_3), "");
}

TEST_F(ServiceInterfaceConfigurationDeathTest, SameInterfaceDifferentNumEventsAsserts)
{
    EXPECT_DEATH(static_cast<void>(interface_config_1 == interface_config_4), "");
}

class ServiceInstanceTest : public Test
{
  protected:
    static constexpr std::string_view kIdString{"idd"};
};

TEST_F(ServiceInstanceTest, RegistryStringViewConstructorUsesStringView)
{
    StringRegistry registry;
    const auto registry_string_view = registry.Insert(kIdString).first;

    const auto instance = ServiceInstance{registry_string_view};
    EXPECT_EQ(instance.id, registry_string_view);
    EXPECT_EQ(instance.id.Data(), registry_string_view.Data());
}

TEST_F(ServiceInstanceTest, StringConstructorAddsStringToRegistry)
{
    const auto instance = ServiceInstance{std::string{kIdString}};
    EXPECT_EQ(instance.id.StringView(), kIdString);

    const auto registry_string_view = InstanceIdRegistry().Insert(kIdString).first;
    EXPECT_EQ(instance.id, registry_string_view);
    EXPECT_EQ(instance.id.Data(), registry_string_view.Data());
}

TEST_F(ServiceInstanceTest, StringViewConstructorAddsStringToRegistry)
{
    const auto instance = ServiceInstance{kIdString};
    EXPECT_EQ(instance.id.StringView(), kIdString);

    const auto registry_string_view = InstanceIdRegistry().Insert(kIdString).first;
    EXPECT_EQ(instance.id, registry_string_view);
    EXPECT_EQ(instance.id.Data(), registry_string_view.Data());
}

TEST_F(ServiceInstanceTest, StringViewLiteralConstructorAddsStringToRegistry)
{
    const auto instance = ServiceInstance{kIdString, LiteralTag{}};
    EXPECT_EQ(instance.id.StringView(), kIdString);

    const auto registry_string_view = InstanceIdRegistry().Insert(kIdString, LiteralTag{}).first;
    EXPECT_EQ(instance.id, registry_string_view);
    EXPECT_EQ(instance.id.Data(), registry_string_view.Data());
}

}  // namespace
}  // namespace score::socom
