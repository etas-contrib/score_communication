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

#ifndef SCORE_GATEWAY_IPC_BINDING_TEST_TEST_CONSTANTS_H
#define SCORE_GATEWAY_IPC_BINDING_TEST_TEST_CONSTANTS_H

#include "score/gateway_ipc_binding/gateway_ipc_binding_mw_com.h"
#include "score/socom/service_interface_definition.h"

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstddef>

namespace score::gateway_ipc_binding
{

inline constexpr std::chrono::seconds kVeryLongTimeout{500};

inline constexpr std::array<std::byte, 4U> kExpectedPayload{
    std::byte{1},
    std::byte{2},
    std::byte{3},
    std::byte{4},
};

using socom::EventId;
using socom::MethodId;

struct SharedMemoryMetadata
{
    std::size_t slot_size;
    std::size_t slot_count;
};

class TestConstants : public ::testing::Test
{
  protected:
    const socom::ServiceInterfaceIdentifier interface{
        "bridged_/test/ipc/BridgedService",
        utils::string_registry::LiteralTag{},
        {1, 0},
    };
    const socom::ServiceInstance instance{"1", utils::string_registry::LiteralTag{}};
    const socom::ServerServiceInterfaceDefinition socom_server_config{
        interface,
        socom::ToNumOfMethods(0),
        socom::ToNumOfEvents(2),
    };

    const SharedMemoryMetadata mw_com_metadata{8232U, 4U};

    const EventId event_id{0};
};

}  // namespace score::gateway_ipc_binding

#endif  // SCORE_GATEWAY_IPC_BINDING_TEST_TEST_CONSTANTS_H
