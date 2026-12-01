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
#include "score/socom/temporary_event_subscription.h"

#include "score/socom/utilities.h"

#include <atomic>
#include <tuple>

namespace score::socom
{
namespace
{

using ::testing::_;
using ::testing::Assign;

}  // namespace

TemporaryEventSubscription::TemporaryEventSubscription(ClientConnector& cc,
                                                       ServerConnectorCallbacksMock& sc_callbacks,
                                                       const EventId& event_id,
                                                       const Brokenness& brokenness)
    : event_id_{event_id}, cc_{cc}
{
    std::atomic<bool> callback_called{true};
    if (brokenness != Brokenness::kNoServerResponseSecondRequester)
    {
        callback_called = false;
        EXPECT_CALL(sc_callbacks, OnEventUpdateRequest(_, event_id)).WillOnce(Assign(&callback_called, true));
    }

    EXPECT_TRUE(cc_.SubscribeEvent(event_id, EventMode::kUpdateAndInitialValue));
    WaitForAtomics(callback_called);
}

TemporaryEventSubscription::TemporaryEventSubscription(ClientConnector& cc, const EventId& event_id)
    : event_id_{event_id}, cc_{cc}
{
    EXPECT_TRUE(cc_.SubscribeEvent(event_id, EventMode::kUpdate));
}

TemporaryEventSubscription::~TemporaryEventSubscription()
{
    // Unsubscription may legitimately fail if the server has already been destroyed.
    std::ignore = cc_.UnsubscribeEvent(event_id_);
}

}  // namespace score::socom
