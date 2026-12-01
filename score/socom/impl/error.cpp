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
#include "score/socom/error.h"

namespace score::socom
{
namespace
{

class SocomErrorDomain final : public score::result::ErrorDomain
{
  public:
    std::string_view MessageFor(const score::result::ErrorCode& code) const noexcept override
    {
        switch (static_cast<Error>(code))
        {
            case Error::kRuntimeErrorServiceNotAvailable:
                return "Service not available";
            case Error::kRuntimeErrorRequestRejected:
                return "Request rejected";
            case Error::kLogicErrorIdOutOfRange:
                return "ID out of range";
            case Error::kRuntimeErrorMalformedPayload:
                return "Malformed payload";
            case Error::kRuntimeErrorPermissionNotAllowed:
                return "Permission not allowed";
            default:
                return "Unknown Error";
        }
    }
};

class ServerConnectorErrorDomain final : public score::result::ErrorDomain
{
  public:
    std::string_view MessageFor(const score::result::ErrorCode& code) const noexcept override
    {
        switch (static_cast<ServerConnectorError>(code))
        {
            case ServerConnectorError::kLogicErrorIdOutOfRange:
                return "ID out of range";
            case ServerConnectorError::kRuntimeErrorNoClientSubscribedForEvent:
                return "No client subscribed for event";
            default:
                return "Unknown Error";
        }
    }
};

class ConstructionErrorDomain final : public score::result::ErrorDomain
{
  public:
    std::string_view MessageFor(const score::result::ErrorCode& code) const noexcept override
    {
        switch (static_cast<ConstructionError>(code))
        {
            case ConstructionError::kDuplicateService:
                return "Duplicate service";
            case ConstructionError::kDuplicateClient:
                return "Duplicate client";
            case ConstructionError::kCallbackMissing:
                return "Callback missing";
            default:
                return "Unknown Error";
        }
    }
};

}  // namespace

score::result::Error MakeError(Error code, std::string_view user_message) noexcept
{
    static constexpr SocomErrorDomain kErrorDomain{};
    return {static_cast<score::result::ErrorCode>(code), kErrorDomain, user_message};
}

score::result::Error MakeError(ServerConnectorError code, std::string_view user_message) noexcept
{
    static constexpr ServerConnectorErrorDomain kErrorDomain{};
    return {static_cast<score::result::ErrorCode>(code), kErrorDomain, user_message};
}

score::result::Error MakeError(ConstructionError code, std::string_view user_message) noexcept
{
    static constexpr ConstructionErrorDomain kErrorDomain{};
    return {static_cast<score::result::ErrorCode>(code), kErrorDomain, user_message};
}

}  // namespace score::socom
