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
#include "score/socom/callback_mocks.h"
#include "score/socom/client_connector_mock.h"
#include "score/socom/runtime_mock.h"
#include "score/socom/server_connector_mock.h"

#include <gtest/gtest.h>

namespace score::socom
{
namespace
{

TEST(MockTest, RuntimeMockInstantiation)
{
    RuntimeMock runtime;
    static_cast<void>(runtime);
}

TEST(MockTest, ClientConnectorMockInstantiation)
{
    ClientConnectorMock client_connector;
    static_cast<void>(client_connector);
}

TEST(MockTest, ServerConnectorMockInstantiation)
{
    ServerConnectorMock server_connector;
    static_cast<void>(server_connector);
}

}  // namespace
}  // namespace score::socom
