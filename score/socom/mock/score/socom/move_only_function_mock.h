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
#ifndef SCORE_SOCOM_MOCK_SCORE_SOCOM_MOVE_ONLY_FUNCTION_MOCK_H
#define SCORE_SOCOM_MOCK_SCORE_SOCOM_MOVE_ONLY_FUNCTION_MOCK_H

#include <gmock/gmock.h>
#include <score/move_only_function.hpp>

#include <cstddef>
#include <functional>
#include <type_traits>
#include <utility>

namespace score::socom
{

namespace internal
{

template <typename Function, typename ReturnType, typename... Args>
class MoveOnlyFunctionMockBase : public ::testing::MockFunction<ReturnType(Args...)>
{
  public:
    using Base = ::testing::MockFunction<ReturnType(Args...)>;

    using Base::Call;

    template <typename FunctionT>
    FunctionT AsFunctionImpl()
    {
        return [this](Args... args) -> ReturnType {
            if constexpr (std::is_void_v<ReturnType>)
            {
                this->Call(std::forward<Args>(args)...);
            }
            else
            {
                return this->Call(std::forward<Args>(args)...);
            }
        };
    }

    std::function<ReturnType(Args...)> AsStdFunction()
    {
        return AsFunctionImpl<std::function<ReturnType(Args...)>>();
    }

    Function AsFunction()
    {
        return AsFunctionImpl<Function>();
    }
};

}  // namespace internal

template <typename Function>
class MoveOnlyFunctionMock;

template <typename ReturnType, typename... Args>
class MoveOnlyFunctionMock<ReturnType(Args...)>
    : public internal::MoveOnlyFunctionMockBase<std::function<ReturnType(Args...)>, ReturnType, Args...>
{
};

template <typename ReturnType, typename... Args>
class MoveOnlyFunctionMock<std::function<ReturnType(Args...)>>
    : public internal::MoveOnlyFunctionMockBase<std::function<ReturnType(Args...)>, ReturnType, Args...>
{
};

template <typename ReturnType, typename... Args, std::size_t StorageSize, std::size_t Alignment>
class MoveOnlyFunctionMock<::score::cpp::move_only_function<ReturnType(Args...), StorageSize, Alignment>>
    : public internal::MoveOnlyFunctionMockBase<
          ::score::cpp::move_only_function<ReturnType(Args...), StorageSize, Alignment>,
          ReturnType,
          Args...>
{
};

}  // namespace score::socom

#endif  // SCORE_SOCOM_MOCK_SCORE_SOCOM_MOVE_ONLY_FUNCTION_MOCK_H
