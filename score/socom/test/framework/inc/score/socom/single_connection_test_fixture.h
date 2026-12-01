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
#ifndef SCORE_SOCOM_TEST_FRAMEWORK_SINGLE_CONNECTION_TEST_FIXTURE_H
#define SCORE_SOCOM_TEST_FRAMEWORK_SINGLE_CONNECTION_TEST_FIXTURE_H

#include "score/socom/client_connector.h"
#include "score/socom/connector_factory.h"
#include "score/socom/server_connector.h"
#include "score/socom/service_interface_definition.h"
#include "score/socom/socom_mocks.h"
#include "score/socom/vector_payload.h"

#include <gtest/gtest.h>

#include <cstddef>

namespace score::socom
{

const Payload& InputData();

const Payload& ErrorData();

class SingleConnectionTest : public ::testing::Test
{
  public:
    const ServiceInterfaceIdentifier service_interface{
        ServiceInterfaceIdentifier{"TestInterface1",
                                   utils::string_registry::LiteralTag{},
                                   ServiceInterfaceIdentifier::Version{1U, 2U}}};
    const ServiceInstance service_instance{"TestInterface1", utils::string_registry::LiteralTag{}};
    std::size_t num_methods{2U};
    std::size_t num_events{3U};
    ConnectorFactory connector_factory{service_interface,
                                       ToNumOfMethods(num_methods),
                                       ToNumOfEvents(num_events),
                                       service_instance};
    static constexpr MethodId kMethodId{0x01U};
    const MethodId min_method_id{0U};
    const MethodId max_method_id{static_cast<MethodId>(connector_factory.GetNumMethods() - 1U)};
    static constexpr EventId kEventId{0x02U};
    const EventId min_event_id{0U};
    const EventId max_event_id{static_cast<EventId>(connector_factory.GetNumEvents() - 1U)};
    const Payload real_payload = MakeVectorPayload(MakeVectorBuffer(1U, 2U, 3U, 4U));
};

}  // namespace score::socom

#endif  // SCORE_SOCOM_TEST_FRAMEWORK_SINGLE_CONNECTION_TEST_FIXTURE_H
