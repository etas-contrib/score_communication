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
#ifndef SCORE_SOCOM_EVENT_H
#define SCORE_SOCOM_EVENT_H

#include <cstdint>

namespace score::socom
{

/// Alias for an event ID.
using EventId = std::uint16_t;

/// Mode of an event subscription.
enum class EventMode : std::uint8_t
{
    kUpdate = 0U,                 ///< Without initial value request.
    kUpdateAndInitialValue = 1U,  ///< With initial value request.
};

/// State of an event subscription.
enum class EventState : std::uint8_t
{
    /// No ClientConnector is subscribed to the event (server view), or subscription not acknowledged (client view).
    kUnsubscribed = 0U,
    /// At least one ClientConnector is subscribed to the event (server view), or subscription acknowledged (client).
    kSubscribed = 1U,
};

}  // namespace score::socom

#endif  // SCORE_SOCOM_EVENT_H
