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
#ifndef SCORE_SOCOM_TEST_FRAMEWORK_MULTI_THREADED_TEST_TEMPLATE_H
#define SCORE_SOCOM_TEST_FRAMEWORK_MULTI_THREADED_TEST_TEMPLATE_H

#include <chrono>
#include <cstddef>
#include <functional>
#include <vector>

namespace score::socom
{

using LoopFunction = std::function<void()>;
using StopCondition = std::function<bool()>;

struct NumIterations
{
    std::size_t max{0U};
    std::size_t current{0U};

    bool operator()();
};

struct Timeout
{
    std::chrono::steady_clock::time_point deadline;

    bool operator()() const;
};

struct AndStop
{
    StopCondition left;
    StopCondition right;

    bool operator()() const;
};

struct OrStop
{
    StopCondition left;
    StopCondition right;

    bool operator()() const;
};

void MultiThreadedTestTemplate(const std::vector<LoopFunction>& thread_functions,
                               const StopCondition& caller_stop_condition);

}  // namespace score::socom

#endif  // SCORE_SOCOM_TEST_FRAMEWORK_MULTI_THREADED_TEST_TEMPLATE_H
