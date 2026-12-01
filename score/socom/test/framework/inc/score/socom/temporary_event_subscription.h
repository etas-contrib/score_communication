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
#ifndef SCORE_SOCOM_TEST_FRAMEWORK_TEMPORARY_EVENT_SUBSCRIPTION_H
#define SCORE_SOCOM_TEST_FRAMEWORK_TEMPORARY_EVENT_SUBSCRIPTION_H

#include "score/socom/client_connector.h"
#include "score/socom/socom_mocks.h"

#include <memory>
#include <vector>

namespace score::socom
{

class TemporaryEventSubscription
{
  public:
    enum class Brokenness
    {
        kNoServerResponse,
        kNoServerResponseSecondRequester,
    };

    TemporaryEventSubscription(ClientConnector& cc,
                               ServerConnectorCallbacksMock& sc_callbacks,
                               const EventId& event_id,
                               const Brokenness& brokenness);

    TemporaryEventSubscription(ClientConnector& cc, const EventId& event_id);

    TemporaryEventSubscription(const TemporaryEventSubscription&) = delete;
    TemporaryEventSubscription(TemporaryEventSubscription&&) = delete;

    ~TemporaryEventSubscription();

    TemporaryEventSubscription& operator=(const TemporaryEventSubscription&) = delete;
    TemporaryEventSubscription& operator=(TemporaryEventSubscription&&) = delete;

  private:
    EventId event_id_;
    ClientConnector& cc_;
};

using Subscriptions = std::vector<std::unique_ptr<TemporaryEventSubscription>>;

}  // namespace score::socom

#endif  // SCORE_SOCOM_TEST_FRAMEWORK_TEMPORARY_EVENT_SUBSCRIPTION_H
