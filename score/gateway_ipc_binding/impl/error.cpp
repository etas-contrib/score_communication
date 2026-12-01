/********************************************************************************
 * Copyright (c) 2026 Contributors to the Eclipse Foundation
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
#include "score/gateway_ipc_binding/error.h"

namespace score::gateway_ipc_binding
{
namespace
{

class MwComBindingErrorDomain final : public score::result::ErrorDomain
{
  public:
    std::string_view MessageFor(const score::result::ErrorCode& code) const noexcept override
    {
        switch (static_cast<MwComBindingError>(code))
        {
            case MwComBindingError::kLogicErrorInvalidInstanceSpecifier:
                return "Not a valid mw::com InstanceSpecifier";
            case MwComBindingError::kRuntimeErrorSomeipdServiceCreationFailed:
                return "Failed to create the SomeipdService skeleton";
            case MwComBindingError::kRuntimeErrorSomeipdServiceOfferFailed:
                return "Failed to offer the SomeipdService instance";
            case MwComBindingError::kRuntimeErrorSomeipdServiceFindFailed:
                return "Failed to start service discovery for the SomeipdService instance";
            case MwComBindingError::kLogicErrorAlreadyStarted:
                return "Server has already been started";
            case MwComBindingError::kLogicErrorInvalidServiceConfiguration:
                return "Invalid bridged service configuration";
            case MwComBindingError::kLogicErrorUnknownEvent:
                return "Event is not part of the bridged service configuration";
            case MwComBindingError::kRuntimeErrorServiceSetupFailed:
                return "Failed to set up a bridged service";
            case MwComBindingError::kRuntimeErrorServiceFindFailed:
                return "Failed to start service discovery for a bridged service instance";
            case MwComBindingError::kRuntimeErrorSampleSizeMismatch:
                return "Configured sample size does not match the mw::com deployment";
            case MwComBindingError::kRuntimeErrorSampleAllocationFailed:
                return "Failed to allocate a mw::com event sample";
            default:
                return "Unknown error";
        }
    }
};

}  // namespace

score::result::Error MakeError(MwComBindingError code, std::string_view user_message) noexcept
{
    static constexpr MwComBindingErrorDomain kErrorDomain{};
    return {static_cast<score::result::ErrorCode>(code), kErrorDomain, user_message};
}

}  // namespace score::gateway_ipc_binding
