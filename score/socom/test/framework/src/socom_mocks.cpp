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
#include "score/socom/socom_mocks.h"

#include <utility>

namespace score::socom
{

DisabledServerConnector::Callbacks CreateServerCallbacks(ServerConnectorCallbacksMock& mock)
{
    return DisabledServerConnector::Callbacks{
        [&mock](auto& connector, auto mid, auto payload, MethodCallReplyDataOpt reply_callback) {
            return mock.OnMethodCall(connector, mid, std::move(payload), std::move(reply_callback));
        },
        [&mock](auto& connector, auto eid, auto state) {
            mock.OnEventSubscriptionChange(connector, eid, state);
        },
        [&mock](auto& connector, auto eid) {
            mock.OnEventUpdateRequest(connector, eid);
        },
        [&mock](auto& connector, auto mid) {
            return mock.OnMethodCallPayloadAllocate(connector, mid);
        },
    };
}

ClientConnector::Callbacks CreateClientCallbacks(ClientConnectorCallbacksMock& mock)
{
    return ClientConnector::Callbacks{
        [&mock](const auto& connector, auto state, const auto& configuration) {
            mock.OnServiceStateChange(connector, state, configuration);
        },
        [&mock](const auto& connector, auto id, auto payload) {
            mock.OnEventUpdate(connector, id, std::move(payload));
        },
        [&mock](const auto& connector, auto id, auto payload) {
            mock.OnRequestedEventUpdate(connector, id, std::move(payload));
        },
        [&mock](const auto& connector, auto id) {
            return mock.OnEventPayloadAllocate(connector, id);
        },
    };
}

}  // namespace score::socom
