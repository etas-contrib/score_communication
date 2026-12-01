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
#ifndef SCORE_SOCOM_MOCK_SCORE_SOCOM_CLIENT_CONNECTOR_MOCK_H
#define SCORE_SOCOM_MOCK_SCORE_SOCOM_CLIENT_CONNECTOR_MOCK_H

#include "score/socom/client_connector.h"

#include <gmock/gmock.h>

namespace score::socom
{

class ClientConnectorMock : public ClientConnector
{
  public:
    MOCK_METHOD(Result<void>, SubscribeEvent, (EventId client_id, EventMode mode), (const, noexcept, override));
    MOCK_METHOD(Result<void>, UnsubscribeEvent, (EventId client_id), (const, noexcept, override));
    MOCK_METHOD(Result<void>, RequestEventUpdate, (EventId client_id), (const, noexcept, override));
    MOCK_METHOD(Result<MethodInvocation::Uptr>,
                CallMethod,
                (MethodId client_id, Payload payload, MethodCallReplyDataOpt reply_data),
                (const, noexcept, override));
    MOCK_METHOD(Result<WritablePayload>, AllocateMethodCallPayload, (MethodId method_id), (noexcept, override));
    MOCK_METHOD(const ServiceInterfaceDefinition&, GetConfiguration, (), (const, noexcept, override));
    MOCK_METHOD(const ServiceInstance&, GetServiceInstance, (), (const, noexcept, override));
    MOCK_METHOD(bool, IsServiceAvailable, (), (const, noexcept, override));
};

}  // namespace score::socom

#endif  // SCORE_SOCOM_MOCK_SCORE_SOCOM_CLIENT_CONNECTOR_MOCK_H
