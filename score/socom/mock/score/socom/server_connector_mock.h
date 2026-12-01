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
#ifndef SCORE_SOCOM_MOCK_SCORE_SOCOM_SERVER_CONNECTOR_MOCK_H
#define SCORE_SOCOM_MOCK_SCORE_SOCOM_SERVER_CONNECTOR_MOCK_H

#include "score/socom/server_connector.h"

#include <gmock/gmock.h>

namespace score::socom
{

class ServerConnectorMock : public DisabledServerConnector, public EnabledServerConnector
{
  public:
    MOCK_METHOD(EnabledServerConnector*, Enable, (), (noexcept, override));
    MOCK_METHOD(DisabledServerConnector*, Disable, (), (noexcept, override));
    MOCK_METHOD(Result<void>, UpdateEvent, (EventId, Payload), (noexcept, override));
    MOCK_METHOD(Result<void>, UpdateRequestedEvent, (EventId, Payload), (noexcept, override));
    MOCK_METHOD(Result<EventMode>, GetEventMode, (EventId), (const, noexcept, override));
    MOCK_METHOD(Result<WritablePayload>, AllocateEventPayload, (EventId event_id), (noexcept, override));
    MOCK_METHOD(const ServerServiceInterfaceDefinition&, GetConfiguration, (), (const, noexcept, override));
    MOCK_METHOD(const ServiceInstance&, GetServiceInstance, (), (const, noexcept, override));
};

}  // namespace score::socom

#endif  // SCORE_SOCOM_MOCK_SCORE_SOCOM_SERVER_CONNECTOR_MOCK_H
