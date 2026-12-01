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
#ifndef SCORE_SOCOM_MOCK_SCORE_SOCOM_CALLBACK_MOCKS_H
#define SCORE_SOCOM_MOCK_SCORE_SOCOM_CALLBACK_MOCKS_H

#include "score/socom/client_connector.h"
#include "score/socom/move_only_function_mock.h"
#include "score/socom/runtime.h"
#include "score/socom/server_connector.h"

#include <gmock/gmock.h>

namespace score::socom
{

// ClientConnector callbacks
using ServiceStateChangeCallbackMock = MoveOnlyFunctionMock<ServiceStateChangeCallback>;
using EventUpdateCallbackMock = MoveOnlyFunctionMock<EventUpdateCallback>;
using EventPayloadAllocateCallbackMock = MoveOnlyFunctionMock<EventPayloadAllocateCallback>;

// ServerConnector callbacks
using EventSubscriptionChangeCallbackMock = MoveOnlyFunctionMock<EventSubscriptionChangeCallback>;
using EventRequestUpdateCallbackMock = MoveOnlyFunctionMock<EventRequestUpdateCallback>;
using MethodCallCallbackMock = MoveOnlyFunctionMock<MethodCallCallback>;
using MethodCallPayloadAllocateCallbackMock = MoveOnlyFunctionMock<MethodCallPayloadAllocateCallback>;

// Method callbacks
using MethodReplyCallbackMock = MoveOnlyFunctionMock<MethodReplyCallback>;

}  // namespace score::socom

#endif  // SCORE_SOCOM_MOCK_SCORE_SOCOM_CALLBACK_MOCKS_H
