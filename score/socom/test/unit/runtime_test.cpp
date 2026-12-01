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
#include "score/socom/runtime.h"
#include "score/socom/connector_factory.h"
#include "score/socom/single_connection_test_fixture.h"
#include "score/socom/socom_mocks.h"
#include "score/socom/utilities.h"

#include <gtest/gtest.h>

#include <vector>

using score::utils::string_registry::LiteralTag;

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

TEST(RuntimeFactoryTest, DefaultConstructorWorks)
{
    const Runtime::Uptr rt = CreateRuntime();
    EXPECT_NE(nullptr, rt);
}

class RuntimeTest : public SingleConnectionTest
{
  protected:
    const std::vector<ServiceInstance> input_find_result{ServiceInstance{"first instance", LiteralTag{}},
                                                         ServiceInstance{"second instance", LiteralTag{}},
                                                         connector_factory.GetInstance()};
    const ServiceInstance expected_find_result{connector_factory.GetInstance()};
};

TEST_F(RuntimeTest, ConstructDuplicateReturnsDuplicateServiceError)
{
    Trace("Socom.CR_Socom_NoExceptionsAndErrorReporting",
          "a runtime that already owns a server connector for a service interface and instance",
          "MakeServerConnector is called again for the same service interface and instance",
          "ConstructionError::kDuplicateService is returned via score::Result");

    ServerConnectorCallbacksMock callbacks;
    const auto scd = connector_factory.CreateServerConnectorWithResult(callbacks);
    ASSERT_TRUE(scd.has_value());

    ServerConnectorCallbacksMock callbacks_2;
    const auto scd_2 = connector_factory.CreateServerConnectorWithResult(callbacks_2);
    const score::Result<DisabledServerConnector::Uptr> duplicate_service =
        score::MakeUnexpected(ConstructionError::kDuplicateService);
    EXPECT_EQ(duplicate_service, scd_2);
}

TEST_F(RuntimeTest, ConstructDuplicateMultipleTimesReturnsDuplicateServiceError)
{
    ServerConnectorCallbacksMock callbacks;
    const auto scd = connector_factory.CreateServerConnectorWithResult(callbacks);
    ASSERT_TRUE(scd.has_value());

    ServerConnectorCallbacksMock callbacks_2;
    const auto scd_2 = connector_factory.CreateServerConnectorWithResult(callbacks_2);

    const score::Result<DisabledServerConnector::Uptr> duplicate_service =
        score::MakeUnexpected(ConstructionError::kDuplicateService);
    ASSERT_EQ(duplicate_service, scd_2);

    ServerConnectorCallbacksMock callbacks_3;
    const auto scd_3 = connector_factory.CreateServerConnectorWithResult(callbacks_3);

    EXPECT_EQ(duplicate_service, scd_3);
}

TEST_F(RuntimeTest, CreatingServerConnectorDeletingItAndRecreatingReturnsValidServerConnector)
{
    ServerConnectorCallbacksMock callbacks;
    {
        const auto scd = connector_factory.CreateServerConnectorWithResult(callbacks);
        ASSERT_TRUE(scd.has_value());
        ServerConnectorCallbacksMock callbacks_2;
        const score::Result<DisabledServerConnector::Uptr> duplicate_service =
            score::MakeUnexpected(ConstructionError::kDuplicateService);
        EXPECT_EQ(duplicate_service, connector_factory.CreateServerConnectorWithResult(callbacks_2));
    }

    {
        const auto scd = connector_factory.CreateServerConnectorWithResult(callbacks);
        ASSERT_TRUE(scd.has_value());
    }
}

TEST_F(RuntimeTest, ConnectorDestroyedAfterRuntimeDoesNotCrash)
{
    DisabledServerConnector::Uptr connector{nullptr};
    {
        ConnectorFactory factory{connector_factory};
        ServerConnectorCallbacksMock callbacks;
        connector = factory.CreateServerConnector(callbacks);
    }
}

}  // namespace
}  // namespace score::socom
