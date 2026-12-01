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
#ifndef SCORE_GATEWAY_IPC_BINDING_ERROR_H
#define SCORE_GATEWAY_IPC_BINDING_ERROR_H

#include "score/result/error.h"
#include "score/result/error_code.h"

#include <string_view>

namespace score::gateway_ipc_binding
{

/// \brief Error conditions of the mw::com binding implementation.
/// \see score/gateway_ipc_binding/gateway_ipc_binding_mw_com.h
enum class MwComBindingError : score::result::ErrorCode
{
    /// The configured string is not a valid mw::com InstanceSpecifier.
    kLogicErrorInvalidInstanceSpecifier,
    /// The SomeipdService skeleton could not be created, e.g. it is missing from mw_com_config.json.
    kRuntimeErrorSomeipdServiceCreationFailed,
    /// OfferService() on the SomeipdService skeleton failed.
    kRuntimeErrorSomeipdServiceOfferFailed,
    /// StartFindService() for the SomeipdService instance failed.
    kRuntimeErrorSomeipdServiceFindFailed,
    /// Start() was called more than once.
    kLogicErrorAlreadyStarted,
    /// A ServiceConfig cannot describe a working bridge, e.g. it has duplicate event names.
    kLogicErrorInvalidServiceConfiguration,
    /// An event ID has no counterpart in the ServiceConfig of the bridged service.
    kLogicErrorUnknownEvent,
    /// A bridged service could not be set up, e.g. it is missing from mw_com_config.json.
    kRuntimeErrorServiceSetupFailed,
    /// StartFindService() for a bridged service instance failed.
    kRuntimeErrorServiceFindFailed,
    /// The sample size mw::com laid out differs from the one derived from the ServiceConfig.
    kRuntimeErrorSampleSizeMismatch,
    /// GenericSkeletonEvent::Allocate() failed, i.e. all sample slots are in use.
    kRuntimeErrorSampleAllocationFailed,
};

/// \brief Construct a score::result::Error in the mw::com binding error domain.
/// \param code Binding error condition enumerator.
/// \param user_message Optional caller-supplied diagnostic context preserved in UserMessage().
/// \return Error whose Message() returns a non-empty description for every defined enumerator and
///         "Unknown error" for out-of-range ErrorCode values.
score::result::Error MakeError(MwComBindingError code, std::string_view user_message = {}) noexcept;

}  // namespace score::gateway_ipc_binding

#endif  // SCORE_GATEWAY_IPC_BINDING_ERROR_H
