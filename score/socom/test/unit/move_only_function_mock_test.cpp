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
#include "score/socom/move_only_function_mock.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <score/move_only_function.hpp>

#include <cstddef>
#include <functional>
#include <memory>
#include <utility>

namespace score::socom
{
namespace
{

using cpp::move_only_function;
using ::testing::ByMove;
using ::testing::Return;

using TaskFunction = move_only_function<void()>;
using ValueReturningFunction = move_only_function<int()>;
using ValueConsumingFunction = move_only_function<void(int), 128U>;
using ReturnValueFunction = move_only_function<std::unique_ptr<int>(int), 128U, alignof(std::max_align_t)>;

void CallCallback(ValueConsumingFunction callback, const int value)
{
    callback(value);
}

TEST(MoveOnlyFunctionMockTest, VoidReturnWorks)
{
    MoveOnlyFunctionMock<ValueConsumingFunction> mock;
    EXPECT_CALL(mock, Call(42)).Times(1);
    mock.AsFunction()(42);
}

TEST(MoveOnlyFunctionMockTest, ValueReturnWorks)
{
    MoveOnlyFunctionMock<ReturnValueFunction> mock;
    EXPECT_CALL(mock, Call(7)).WillOnce(Return(ByMove(std::make_unique<int>(11))));
    const auto result = mock.AsFunction()(7);
    ASSERT_NE(result, nullptr);
    EXPECT_EQ(*result, 11);
}

TEST(MoveOnlyFunctionMockTest, PassedIntoFunction)
{
    MoveOnlyFunctionMock<ValueConsumingFunction> mock;
    EXPECT_CALL(mock, Call(42)).Times(1);
    CallCallback(mock.AsFunction(), 42);
}

TEST(MoveOnlyFunctionMockTest, NoArgumentsNoReturnValueWorks)
{
    MoveOnlyFunctionMock<TaskFunction> mock;
    EXPECT_CALL(mock, Call()).Times(1);
    mock.AsFunction()();
}

TEST(MoveOnlyFunctionMockTest, NoArgumentsWithReturnValueWorks)
{
    MoveOnlyFunctionMock<ValueReturningFunction> mock;
    EXPECT_CALL(mock, Call()).Times(1).WillOnce(Return(42));
    EXPECT_EQ(mock.AsFunction()(), 42);
}

TEST(MoveOnlyFunctionMockTest, ConstructionFromSignatureWorks)
{
    MoveOnlyFunctionMock<int(int)> mock;
    EXPECT_CALL(mock, Call(42)).Times(1).WillOnce(Return(11));
    EXPECT_EQ(11, mock.AsFunction()(42));
}

TEST(MoveOnlyFunctionMockTest, ConstructionFromStdFunctionWorks)
{
    using FunctionT = std::function<int(int)>;
    MoveOnlyFunctionMock<FunctionT> mock;
    EXPECT_CALL(mock, Call(42)).Times(1).WillOnce(Return(11));
    EXPECT_EQ(11, mock.AsFunction()(42));
}

}  // namespace
}  // namespace score::socom
