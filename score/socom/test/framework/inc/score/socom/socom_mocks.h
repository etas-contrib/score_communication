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
#ifndef SCORE_SOCOM_TEST_FRAMEWORK_SOCOM_MOCKS_H
#define SCORE_SOCOM_TEST_FRAMEWORK_SOCOM_MOCKS_H

#include "score/socom/callback_mocks.h"
#include "score/socom/client_connector.h"
#include "score/socom/event.h"
#include "score/socom/server_connector.h"

#include <gmock/gmock.h>

namespace score::socom
{

struct ClientConnectorCallbacksNaggyMock
{
    MOCK_METHOD(void,
                OnServiceStateChange,
                (const ClientConnector&, ServiceState, const ServerServiceInterfaceDefinition&));
    MOCK_METHOD(void, OnEventUpdate, (const ClientConnector&, EventId, Payload));
    MOCK_METHOD(void, OnRequestedEventUpdate, (const ClientConnector&, EventId, Payload));
    MOCK_METHOD(score::Result<WritablePayload>, OnEventPayloadAllocate, (const ClientConnector&, EventId));
};

struct ServerConnectorCallbacksNaggyMock
{
    MOCK_METHOD(MethodInvocation::Uptr,
                OnMethodCall,
                (EnabledServerConnector&, MethodId, Payload, MethodCallReplyDataOpt));
    MOCK_METHOD(void, OnEventSubscriptionChange, (EnabledServerConnector&, EventId, EventState));
    MOCK_METHOD(void, OnEventUpdateRequest, (EnabledServerConnector&, EventId));
    MOCK_METHOD(score::Result<WritablePayload>, OnMethodCallPayloadAllocate, (EnabledServerConnector&, MethodId));
};

using ServerConnectorCallbacksMock = ::testing::StrictMock<ServerConnectorCallbacksNaggyMock>;
using ClientConnectorCallbacksMock = ::testing::StrictMock<ClientConnectorCallbacksNaggyMock>;

DisabledServerConnector::Callbacks CreateServerCallbacks(ServerConnectorCallbacksMock& mock);

ClientConnector::Callbacks CreateClientCallbacks(ClientConnectorCallbacksMock& mock);

}  // namespace score::socom

#endif  // SCORE_SOCOM_TEST_FRAMEWORK_SOCOM_MOCKS_H
