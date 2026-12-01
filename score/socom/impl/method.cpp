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
#include "score/socom/method.h"

#include "score/socom/impl/temporary_thread_id_add.h"

#include <score/assert.hpp>

#include <utility>

namespace score::socom
{

MethodCallReplyData::MethodCallReplyData(MethodReplyCallback reply_callback,
                                         std::optional<WritablePayload> reply_payload)
    : reply_callback_(std::move(reply_callback)), reply_payload_(std::move(reply_payload))
{
    SCORE_LANGUAGE_FUTURECPP_ASSERT(!reply_callback_.empty());
}

void MethodCallReplyData::Reply(const MethodResult& method_reply) const
{
    const auto stop_block_token = weak_stop_block_token_.lock();
    if (stop_block_token != nullptr)
    {
#ifdef WITH_SOCOM_DEADLOCK_DETECTION
        SCORE_LANGUAGE_FUTURECPP_ASSERT(deadlock_detector_ != nullptr);
        const TemporaryThreadIdAdd tmptia{deadlock_detector_->EnterCallback()};
#endif
        reply_callback_(method_reply);
    }
}

void MethodCallReplyData::SetBlockToken(WeakReferenceToken weak_stop_block_token
#ifdef WITH_SOCOM_DEADLOCK_DETECTION
                                        ,
                                        DeadlockDetector& deadlock_detector
#endif
)
{
    weak_stop_block_token_ = std::move(weak_stop_block_token);
#ifdef WITH_SOCOM_DEADLOCK_DETECTION
    deadlock_detector_ = &deadlock_detector;
#endif
}

}  // namespace score::socom
