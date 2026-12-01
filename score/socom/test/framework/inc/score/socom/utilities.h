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
#ifndef SCORE_SOCOM_TEST_FRAMEWORK_UTILITIES_H
#define SCORE_SOCOM_TEST_FRAMEWORK_UTILITIES_H

#include "score/socom/payload.h"
#include "score/socom/server_connector.h"
#include "score/socom/socom_mocks.h"
#include "score/socom/vector_payload.h"

#include <gmock/gmock.h>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <future>
#include <iterator>
#include <memory>
#include <optional>
#include <ostream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace score::socom
{

using CallbacksCalled = std::vector<std::reference_wrapper<const std::atomic<bool>>>;

template <typename T>
void WaitForAtomics(const T& status)
{
    while (!status)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
}

template <typename T, typename... Ts>
void WaitForAtomics(const T& status, Ts&&... stati)
{
    WaitForAtomics(status);
    WaitForAtomics(std::forward<Ts>(stati)...);
}

void WaitForAtomicsCont(const std::vector<std::atomic<bool>>& stati);

void WaitForAtomicsCont(const CallbacksCalled& stati);

struct UntilEqualsValue
{
    const std::atomic<std::size_t>& counter;
    const std::size_t target;

    bool operator!() const;
};

std::string DiffSeconds(const std::chrono::steady_clock::time_point& start);

class DestructorPrinter
{
  public:
    DestructorPrinter(std::chrono::steady_clock::time_point start, std::string message);

    DestructorPrinter(const DestructorPrinter&) = default;
    DestructorPrinter(DestructorPrinter&&) = default;

    ~DestructorPrinter();

    DestructorPrinter& operator=(const DestructorPrinter&) = delete;
    DestructorPrinter& operator=(DestructorPrinter&&) = delete;

  private:
    const std::chrono::steady_clock::time_point start_;
    const std::string message_;
};

template <typename T>
class OptionalReference
{
  public:
    OptionalReference() = default;

    // NOLINTNEXTLINE(google-explicit-constructor): intentional implicit construction from reference
    OptionalReference(T& value) : data_{value} {}

    explicit operator bool() const
    {
        return data_.has_value();
    }

    T& operator*()
    {
        return data_->get();
    }

    const T& operator*() const
    {
        return data_->get();
    }

  private:
    std::optional<std::reference_wrapper<T>> data_;
};

template <typename T>
void Append(std::vector<T>& dst, std::vector<T>&& src)
{
    dst.insert(std::end(dst), std::make_move_iterator(std::begin(src)), std::make_move_iterator(std::end(src)));
}

std::vector<ServerServiceInterfaceDefinition> CreateServiceInterfaces(std::size_t num);

ServerServiceInterfaceDefinition CreateServiceInterfaceConfiguration(std::size_t interface_id);

std::vector<ServiceInstance> CreateInstances(std::size_t num);

ServiceInstance CreateServiceInstance(std::size_t instance_id);

inline auto PayloadEq(const Payload& expected)
{
    auto cloned = std::make_shared<Payload>(ClonePayload(expected));
    return ::testing::Truly([cloned](const Payload& p) {
        return p == *cloned;
    });
}

inline auto CreateCheckUpdateCount(std::atomic<std::uint32_t>& num_callback_called,
                                   const std::size_t& count,
                                   std::promise<void> event_received)
{
    num_callback_called = 0U;
    return [&num_callback_called,
            count,
            event_received = std::make_shared<std::promise<void>>(std::move(event_received))]() {
        auto previous_count = num_callback_called.load();
        while (!num_callback_called.compare_exchange_weak(previous_count, previous_count + 1U))
        {
        }
        if (count == static_cast<std::size_t>(previous_count + 1U))
        {
            event_received->set_value();
        }
    };
}

template <typename Ret, typename... Args>
std::ostream& operator<<(std::ostream& out, const std::function<Ret(Args...)>& /*function*/)
{
    return out;
}

std::ostream& operator<<(std::ostream& out, const MethodResult& method_result);

std::ostream& operator<<(std::ostream& out, const ServiceInterfaceDefinition& service_interface_configuration);

std::ostream& operator<<(std::ostream& out, const ServerServiceInterfaceDefinition& conf);

std::ostream& operator<<(std::ostream& out, const ServiceState& state);

std::ostream& operator<<(std::ostream& out, const ConstructionError& error);

bool operator==(const DisabledServerConnector& lhs, const DisabledServerConnector& rhs);

}  // namespace score::socom

#endif  // SCORE_SOCOM_TEST_FRAMEWORK_UTILITIES_H
