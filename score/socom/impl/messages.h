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
#ifndef SCORE_SOCOM_IMPL_MESSAGES_H
#define SCORE_SOCOM_IMPL_MESSAGES_H

#include "score/socom/client_connector.h"
#include "score/socom/event.h"
#include "score/socom/impl/endpoint.h"

namespace score::socom::message
{

struct ServiceStateChange
{
    using ReturnType = void;
    const ServiceState state;
    const ServerServiceInterfaceDefinition& configuration;
};

struct ConnectReturn
{
    using ReturnType = void;
    const ServerConnectorEndpoint endpoint;
    const ServiceStateChange service_state;
};

struct Connect
{
    using ReturnType = score::Result<message::ConnectReturn>;
    ClientConnectorEndpoint& endpoint;
};

struct CallMethod
{
    using ReturnType = score::Result<MethodInvocation::Uptr>;
    const MethodId id;
    Payload payload;
    MethodCallReplyDataOpt reply_data;
};

struct SubscribeEvent
{
    using ReturnType = score::Result<void>;
    const EventId id;
    const EventMode mode;
};

struct UnsubscribeEvent
{
    using ReturnType = score::Result<void>;
    const EventId id;
};

struct RequestEventUpdate
{
    using ReturnType = score::Result<void>;
    const EventId id;
};

struct UpdateEvent
{
    using ReturnType = void;
    const EventId id;
    Payload payload;
};

struct UpdateRequestedEvent
{
    using ReturnType = void;
    const EventId id;
    Payload payload;
};

struct AllocateEventPayload
{
    using ReturnType = score::Result<WritablePayload>;
    const EventId id;
};

struct AllocateMethodCallPayload
{
    using ReturnType = score::Result<WritablePayload>;
    const MethodId id;
};

}  // namespace score::socom::message

#endif  // SCORE_SOCOM_IMPL_MESSAGES_H
