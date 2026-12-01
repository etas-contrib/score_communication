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
#ifndef SCORE_SOCOM_ERROR_H
#define SCORE_SOCOM_ERROR_H

#include "score/result/error_code.h"
#include "score/result/error_domain.h"
#include "score/result/result.h"

#include <string_view>

namespace score::socom
{

/// Error conditions when using ClientConnector.
enum class Error : score::result::ErrorCode
{
    /// Service state is not ServiceState::kAvailable.
    kRuntimeErrorServiceNotAvailable,
    /// Request is rejected.
    kRuntimeErrorRequestRejected,
    /// Event or method ID is out of range.
    kLogicErrorIdOutOfRange,
    /// Payload cannot be deserialized.
    kRuntimeErrorMalformedPayload,
    /// Access is denied.
    kRuntimeErrorPermissionNotAllowed,
};

score::result::Error MakeError(Error code, std::string_view user_message = "") noexcept;

/// Error conditions when using EnabledServerConnector.
enum class ServerConnectorError : score::result::ErrorCode
{
    /// Event or method ID is out of range.
    kLogicErrorIdOutOfRange,
    /// No client is subscribed for the requested event.
    kRuntimeErrorNoClientSubscribedForEvent,
};

score::result::Error MakeError(ServerConnectorError code, std::string_view user_message = "") noexcept;

/// Errors upon connector construction.
enum class ConstructionError : score::result::ErrorCode
{
    /// Service identifier already exists.
    kDuplicateService,
    /// Client already exists.
    kDuplicateClient,
    /// At least one of the provided callbacks is missing.
    kCallbackMissing,
};

score::result::Error MakeError(ConstructionError code, std::string_view user_message = "") noexcept;

}  // namespace score::socom

#endif  // SCORE_SOCOM_ERROR_H
