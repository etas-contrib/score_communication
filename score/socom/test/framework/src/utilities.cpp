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
#include "score/socom/utilities.h"

#include "score/socom/client_connector.h"
#include "score/socom/error.h"
#include "score/socom/method.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <iostream>
#include <string>
#include <utility>

namespace score::socom
{
namespace
{

ServiceInterfaceIdentifier CreateServiceInterface(const std::size_t interface_id)
{
    return ServiceInterfaceIdentifier{std::string{"interface_" + std::to_string(interface_id)}, {4U, 2U}};
}

}  // namespace

void WaitForAtomicsCont(const std::vector<std::atomic<bool>>& stati)
{
    for (const auto& status : stati)
    {
        WaitForAtomics(status);
    }
}

void WaitForAtomicsCont(const CallbacksCalled& stati)
{
    for (const auto& status : stati)
    {
        WaitForAtomics(status.get());
    }
}

bool UntilEqualsValue::operator!() const
{
    return counter < target;
}

std::string DiffSeconds(const std::chrono::steady_clock::time_point& start)
{
    using FloatSeconds = std::chrono::duration<float>;
    const auto diff = std::chrono::duration_cast<FloatSeconds>(std::chrono::steady_clock::now() - start).count();
    return std::to_string(diff) + "s";
}

DestructorPrinter::DestructorPrinter(std::chrono::steady_clock::time_point start, std::string message)
    : start_{start}, message_{std::move(message)}
{
}

DestructorPrinter::~DestructorPrinter()
{
    std::cout << DiffSeconds(start_) << " " << message_ << std::endl;
}

ServerServiceInterfaceDefinition CreateServiceInterfaceConfiguration(const std::size_t interface_id)
{
    return ServerServiceInterfaceDefinition{CreateServiceInterface(interface_id), {}, {}};
}

std::vector<ServerServiceInterfaceDefinition> CreateServiceInterfaces(const std::size_t num)
{
    std::vector<ServerServiceInterfaceDefinition> interfaces;
    interfaces.reserve(num);
    for (std::size_t i = 0U; i < num; ++i)
    {
        interfaces.emplace_back(CreateServiceInterfaceConfiguration(i));
    }
    return interfaces;
}

ServiceInstance CreateServiceInstance(std::size_t instance_id)
{
    return ServiceInstance{std::string{"instance_" + std::to_string(instance_id)}};
}

std::vector<ServiceInstance> CreateInstances(const std::size_t num)
{
    std::vector<ServiceInstance> instances;
    instances.reserve(num);
    for (std::size_t i = 0U; i < num; ++i)
    {
        instances.emplace_back(CreateServiceInstance(i));
    }
    return instances;
}

std::ostream& operator<<(std::ostream& out, [[maybe_unused]] const MethodResult& method_result)
{
    return out;
}

std::ostream& operator<<(std::ostream& out,
                         [[maybe_unused]] const ServiceInterfaceDefinition& service_interface_configuration)
{
    return out;
}

std::ostream& operator<<(std::ostream& out, const ServerServiceInterfaceDefinition& conf)
{
    return operator<<(out, static_cast<ServiceInterfaceDefinition>(conf));
}

std::ostream& operator<<(std::ostream& out, const ServiceState& state)
{
    switch (state)
    {
        case ServiceState::kAvailable:
            out << "ServiceState::kAvailable";
            break;
        case ServiceState::kNotAvailable:
            out << "ServiceState::kNotAvailable";
            break;
        default:
            out << "ServiceState::<unknown>";
            break;
    }
    return out;
}

std::ostream& operator<<(std::ostream& out, const ConstructionError& error)
{
    switch (error)
    {
        case ConstructionError::kCallbackMissing:
            out << "ConstructionError::kCallbackMissing";
            break;
        case ConstructionError::kDuplicateService:
            out << "ConstructionError::kDuplicateService";
            break;
        case ConstructionError::kDuplicateClient:
            out << "ConstructionError::kDuplicateClient";
            break;
        default:
            out << "ConstructionError::<unknown>";
            break;
    }
    return out;
}

bool operator==([[maybe_unused]] const DisabledServerConnector& lhs,
                [[maybe_unused]] const DisabledServerConnector& rhs)
{
    ADD_FAILURE();
    return false;
}

}  // namespace score::socom
