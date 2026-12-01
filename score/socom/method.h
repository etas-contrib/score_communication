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
#ifndef SCORE_SOCOM_METHOD_H
#define SCORE_SOCOM_METHOD_H

#include "score/socom/error.h"
#include "score/socom/payload.h"
#include "score/socom/reference_token.h"

#include <score/move_only_function.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <utility>
#include <variant>

namespace score::socom
{

/// Alias for a method ID.
using MethodId = std::uint16_t;

/// Overloaded functor helper for std::visit.
template <class... Ts>
struct Visitor : Ts...
{
    using Ts::operator()...;
};

template <class... Ts>
Visitor(Ts...) -> Visitor<Ts...>;

/// RAII handle for an active method call (see ClientConnector::CallMethod).
class MethodInvocation
{
  public:
    using Uptr = std::unique_ptr<MethodInvocation>;

    MethodInvocation() = default;
    virtual ~MethodInvocation() noexcept = default;

    MethodInvocation(const MethodInvocation&) = delete;
    MethodInvocation(MethodInvocation&&) = delete;

    MethodInvocation& operator=(const MethodInvocation&) = delete;
    MethodInvocation& operator=(MethodInvocation&&) = delete;
};

/// Result of a successful method call.
struct ApplicationReturn
{
    explicit ApplicationReturn(Payload p = EmptyPayload()) : payload{std::move(p)} {}

    Payload payload;
};

/// Result of a failed method call with an application error code.
struct ApplicationError
{
    using Code = std::int32_t;

    explicit ApplicationError(Payload p = EmptyPayload()) : payload{std::move(p)} {}

    explicit ApplicationError(Code c, Payload p = EmptyPayload()) : code{c}, payload{std::move(p)} {}

    Code code{};
    Payload payload;
};

/// Response variant for a method call.
using MethodResult = std::variant<ApplicationReturn, ApplicationError, Error>;

inline bool operator==(const ApplicationReturn& lhs, const ApplicationReturn& rhs)
{
    return lhs.payload == rhs.payload;
}

inline bool operator!=(const ApplicationReturn& lhs, const ApplicationReturn& rhs)
{
    return !(lhs == rhs);
}

inline bool operator==(const ApplicationError& lhs, const ApplicationError& rhs)
{
    return (lhs.code == rhs.code) && (lhs.payload == rhs.payload);
}

inline bool operator!=(const ApplicationError& lhs, const ApplicationError& rhs)
{
    return !(lhs == rhs);
}

/// Callback invoked when a method reply arrives.
using MethodReplyCallback = score::cpp::move_only_function<void(const MethodResult&)>;

namespace client_connector
{
class Impl;
}

/// Callback and optional pre-allocated reply payload buffer for a method call.
class MethodCallReplyData
{
  public:
    MethodCallReplyData(MethodReplyCallback reply_callback, std::optional<WritablePayload> reply_payload);

    std::optional<WritablePayload>& GetReplyPayload()
    {
        return reply_payload_;
    }

    void Reply(const MethodResult& method_reply) const;

  private:
    friend class client_connector::Impl;

    void SetBlockToken(WeakReferenceToken weak_stop_block_token
#ifdef WITH_SOCOM_DEADLOCK_DETECTION
                       ,
                       DeadlockDetector& deadlock_detector
#endif
    );

    MethodReplyCallback reply_callback_;
    std::optional<WritablePayload> reply_payload_;
    WeakReferenceToken weak_stop_block_token_;
#ifdef WITH_SOCOM_DEADLOCK_DETECTION
    DeadlockDetector* deadlock_detector_{nullptr};
#endif
};

using MethodCallReplyDataOpt = std::optional<MethodCallReplyData>;

}  // namespace score::socom

#endif  // SCORE_SOCOM_METHOD_H
