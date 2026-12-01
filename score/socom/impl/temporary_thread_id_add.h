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
#ifndef SCORE_SOCOM_IMPL_TEMPORARY_THREAD_ID_ADD_H
#define SCORE_SOCOM_IMPL_TEMPORARY_THREAD_ID_ADD_H

#include <score/move_only_function.hpp>

#include <mutex>
#include <thread>
#include <vector>

namespace score::socom
{

/// RAII guard that registers the current thread ID on construction and removes it on destruction.
class TemporaryThreadIdAdd final
{
  public:
    TemporaryThreadIdAdd(std::mutex& mutex, std::vector<std::thread::id>& thread_ids);
    ~TemporaryThreadIdAdd() noexcept;

    TemporaryThreadIdAdd(const TemporaryThreadIdAdd&) = delete;
    TemporaryThreadIdAdd(TemporaryThreadIdAdd&&) = delete;
    TemporaryThreadIdAdd& operator=(const TemporaryThreadIdAdd&) = delete;
    TemporaryThreadIdAdd& operator=(TemporaryThreadIdAdd&&) = delete;

  private:
    std::mutex& mutex_;
    std::vector<std::thread::id>& thread_ids_;
    std::thread::id id_;
};

/// Tracks active callback threads so connector destructors detect self-destruction deadlocks.
class DeadlockDetector
{
  public:
    using OnDeadlockDetectedCallback = cpp::move_only_function<void()>;

    /// Registers the current thread until the returned RAII guard is destroyed.
    TemporaryThreadIdAdd EnterCallback();

    /// Checks for a self-destruction deadlock and terminates the process if detected.
    void CheckDeadlock(const OnDeadlockDetectedCallback& on_deadlock_detected) noexcept;

  private:
    std::mutex mutex_;
    std::vector<std::thread::id> thread_ids_;
};

}  // namespace score::socom

#endif  // SCORE_SOCOM_IMPL_TEMPORARY_THREAD_ID_ADD_H
