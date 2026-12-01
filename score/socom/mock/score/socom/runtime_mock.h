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
#ifndef SCORE_SOCOM_MOCK_SCORE_SOCOM_RUNTIME_MOCK_H
#define SCORE_SOCOM_MOCK_SCORE_SOCOM_RUNTIME_MOCK_H

#include "score/socom/runtime.h"

#include <gmock/gmock.h>

namespace score::socom
{

class RuntimeMock : public Runtime
{
  public:
    MOCK_METHOD(Result<ClientConnector::Uptr>,
                MakeClientConnector,
                (ServiceInterfaceDefinition, ServiceInstance, ClientConnector::Callbacks),
                (noexcept, override));
    MOCK_METHOD(Result<DisabledServerConnector::Uptr>,
                MakeServerConnector,
                (ServerServiceInterfaceDefinition, ServiceInstance, DisabledServerConnector::Callbacks),
                (noexcept, override));
};

}  // namespace score::socom

#endif  // SCORE_SOCOM_MOCK_SCORE_SOCOM_RUNTIME_MOCK_H
