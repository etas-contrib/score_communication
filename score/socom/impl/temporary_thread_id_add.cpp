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
#include "score/socom/impl/temporary_thread_id_add.h"

#include <score/assert.hpp>

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <mutex>

namespace score::socom
{

TemporaryThreadIdAdd::TemporaryThreadIdAdd(std::mutex& mutex, std::vector<std::thread::id>& thread_ids)
    : mutex_{mutex}, thread_ids_{thread_ids}, id_{std::this_thread::get_id()}
{
    const std::lock_guard<std::mutex> lock{mutex_};
    thread_ids_.emplace_back(id_);
}

TemporaryThreadIdAdd::~TemporaryThreadIdAdd() noexcept
{
    const std::lock_guard<std::mutex> lock{mutex_};
    const auto id = std::find(std::begin(thread_ids_), std::end(thread_ids_), id_);
    SCORE_LANGUAGE_FUTURECPP_ASSERT(std::end(thread_ids_) != id);
    thread_ids_.erase(id);
}

TemporaryThreadIdAdd DeadlockDetector::EnterCallback()
{
    return TemporaryThreadIdAdd{mutex_, thread_ids_};
}

void DeadlockDetector::CheckDeadlock(const OnDeadlockDetectedCallback& on_deadlock_detected) noexcept
{
    const std::lock_guard<std::mutex> lock{mutex_};
    const auto thread_id = std::find(std::begin(thread_ids_), std::end(thread_ids_), std::this_thread::get_id());
    if (std::end(thread_ids_) != thread_id)
    {
        on_deadlock_detected();
        std::abort();
    }
}

}  // namespace score::socom
