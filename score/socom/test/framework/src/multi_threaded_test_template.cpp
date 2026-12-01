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
#include "score/socom/multi_threaded_test_template.h"

#include "score/socom/utilities.h"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <functional>
#include <future>
#include <iterator>
#include <thread>
#include <vector>

namespace score::socom
{
namespace
{

using ThreadFunction = std::function<void(StopCondition, std::atomic<bool>&, const std::atomic<bool>&)>;

ThreadFunction CreateThreadFunction(const LoopFunction& fun)
{
    const auto thread_fun = [&fun](const StopCondition& stop_condition,
                                   std::atomic<bool>& thread_started,
                                   const std::atomic<bool>& start_loop) {
        thread_started = true;
        while (!start_loop)
        {
            std::this_thread::yield();
        }
        for (; !stop_condition();)
        {
            fun();
        }
    };
    return thread_fun;
}

}  // namespace

bool NumIterations::operator()()
{
    return current++ >= max;
}

bool Timeout::operator()() const
{
    return std::chrono::steady_clock::now() >= deadline;
}

bool AndStop::operator()() const
{
    // Both predicates must always be evaluated without short-circuiting.
    const auto left_result = left();
    const auto right_result = right();
    return left_result && right_result;
}

bool OrStop::operator()() const
{
    // Both predicates must always be evaluated without short-circuiting.
    const auto left_result = left();
    const auto right_result = right();
    return left_result || right_result;
}

void MultiThreadedTestTemplate(const std::vector<LoopFunction>& thread_functions,
                               const StopCondition& caller_stop_condition)
{
    constexpr std::size_t kNumIterations{100U};
    constexpr auto kDefaultTimeout = std::chrono::seconds{5};
    const auto stop_condition = OrStop{Timeout{std::chrono::steady_clock::now() + kDefaultTimeout},
                                       AndStop{NumIterations{kNumIterations}, caller_stop_condition}};

    auto threads_started = std::vector<std::atomic<bool>>(thread_functions.size());
    auto results = std::vector<std::future<void>>();
    results.reserve(thread_functions.size());

    std::atomic<bool> start_loops{false};
    auto threads_started_iter = std::begin(threads_started);
    for (const auto& thread_fun : thread_functions)
    {
        *threads_started_iter = false;
        results.emplace_back(std::async(std::launch::async,
                                        CreateThreadFunction(thread_fun),
                                        stop_condition,
                                        std::ref(*threads_started_iter),
                                        std::cref(start_loops)));
        ++threads_started_iter;
    }

    WaitForAtomicsCont(threads_started);
    start_loops = true;

    results.clear();
}

}  // namespace score::socom
