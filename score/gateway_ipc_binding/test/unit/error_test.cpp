/********************************************************************************
 * Copyright (c) 2026 Contributors to the Eclipse Foundation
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

#include "score/gateway_ipc_binding/error.h"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <string_view>

namespace score::gateway_ipc_binding
{
namespace
{

class ForeignErrorDomain final : public score::result::ErrorDomain
{
  public:
    std::string_view MessageFor(const score::result::ErrorCode& /*code*/) const noexcept override
    {
        return "Foreign domain error";
    }
};

constexpr ForeignErrorDomain kForeignDomain{};

constexpr std::size_t kActiveEnumeratorCount{11U};
constexpr std::string_view kEmptyUserMessage{};
constexpr std::string_view kCustomUserMessage{"gateway_ipc_binding diagnostic context"};
constexpr std::string_view kUnknownErrorMessage{"Unknown error"};

constexpr std::array<MwComBindingError, kActiveEnumeratorCount> kActiveEnumerators{
    MwComBindingError::kLogicErrorInvalidInstanceSpecifier,
    MwComBindingError::kRuntimeErrorSomeipdServiceCreationFailed,
    MwComBindingError::kRuntimeErrorSomeipdServiceOfferFailed,
    MwComBindingError::kRuntimeErrorSomeipdServiceFindFailed,
    MwComBindingError::kLogicErrorAlreadyStarted,
    MwComBindingError::kLogicErrorInvalidServiceConfiguration,
    MwComBindingError::kLogicErrorUnknownEvent,
    MwComBindingError::kRuntimeErrorServiceSetupFailed,
    MwComBindingError::kRuntimeErrorServiceFindFailed,
    MwComBindingError::kRuntimeErrorSampleSizeMismatch,
    MwComBindingError::kRuntimeErrorSampleAllocationFailed,
};

static_assert(noexcept(MakeError(MwComBindingError::kLogicErrorInvalidInstanceSpecifier)));
static_assert(noexcept(MakeError(MwComBindingError::kLogicErrorInvalidInstanceSpecifier, kCustomUserMessage)));

TEST(ErrorTest, DefinedEnumeratorsShareDomainAndMapToDistinctMessages)
{
    ::testing::Test::RecordProperty("lobster-tracing",
                                    "GatewayIpcBinding.CR_GatewayIpcBinding_NoExceptionsAndErrorReporting");
    ::testing::Test::RecordProperty("given", "all defined MwComBindingError enumerators");
    ::testing::Test::RecordProperty("when", "MakeError is called with and without a user message");
    ::testing::Test::RecordProperty(
        "then", "each enumerator binds to the singleton binding error domain with a distinct non-empty message");

    ASSERT_EQ(kActiveEnumerators.size(), kActiveEnumeratorCount);

    for (std::size_t i{0U}; i < kActiveEnumerators.size(); ++i)
    {
        SCOPED_TRACE(i);
        const auto code = kActiveEnumerators.at(i);
        const auto raw_code = static_cast<score::result::ErrorCode>(code);
        const auto err_i = MakeError(code);
        const auto err_i_with_context = MakeError(code, kCustomUserMessage);
        const score::result::Error adl_constructed{code};
        const score::result::Error foreign_same_code{raw_code, kForeignDomain, kEmptyUserMessage};

        // score::result::Error::operator== compares both ErrorCode and singleton ErrorDomain
        // address. Matching repeated MakeError calls while rejecting a foreign domain with the
        // identical ErrorCode verifies every call binds to the same singleton ErrorDomain.
        EXPECT_EQ(*err_i, raw_code);
        EXPECT_EQ(err_i, MakeError(code));
        EXPECT_EQ(err_i, adl_constructed);
        EXPECT_EQ(err_i, err_i_with_context);
        EXPECT_FALSE(err_i != MakeError(code));
        EXPECT_NE(err_i, foreign_same_code);
        EXPECT_EQ(err_i.UserMessage(), kEmptyUserMessage);
        EXPECT_EQ(err_i_with_context.UserMessage(), kCustomUserMessage);
        EXPECT_EQ(err_i_with_context.Message(), err_i.Message());
        EXPECT_NE(err_i.Message(), kEmptyUserMessage);
        EXPECT_NE(err_i.Message(), kUnknownErrorMessage);

        for (std::size_t j{i + 1U}; j < kActiveEnumerators.size(); ++j)
        {
            SCOPED_TRACE(j);
            const auto err_j = MakeError(kActiveEnumerators.at(j));
            EXPECT_NE(err_i, err_j);
            EXPECT_FALSE(err_i == err_j);
            EXPECT_NE(err_i.Message(), err_j.Message());
        }
    }
}

TEST(ErrorTest, OutOfRangeCodesReturnUnknownErrorAndPreserveUserMessage)
{
    ::testing::Test::RecordProperty("lobster-tracing",
                                    "GatewayIpcBinding.CR_GatewayIpcBinding_NoExceptionsAndErrorReporting");
    ::testing::Test::RecordProperty("given", "out-of-range integer values cast to MwComBindingError");
    ::testing::Test::RecordProperty("when", "MakeError is called with a diagnostic user message");
    ::testing::Test::RecordProperty("then",
                                    "MakeError returns the Unknown error message while preserving the user message");

    constexpr score::result::ErrorCode kBelowFirstEnumerator{
        static_cast<score::result::ErrorCode>(MwComBindingError::kLogicErrorInvalidInstanceSpecifier) - 1};
    constexpr score::result::ErrorCode kPastLastEnumerator{
        static_cast<score::result::ErrorCode>(MwComBindingError::kRuntimeErrorSampleAllocationFailed) + 1};
    constexpr score::result::ErrorCode kMaxByteErrorCode{255};
    constexpr score::result::ErrorCode kLargeErrorCode{999};
    constexpr std::size_t kOutOfRangeCount{4U};

    constexpr std::array<score::result::ErrorCode, kOutOfRangeCount> kOutOfRangeCodes{
        kBelowFirstEnumerator,
        kPastLastEnumerator,
        kMaxByteErrorCode,
        kLargeErrorCode,
    };

    ASSERT_EQ(kOutOfRangeCodes.size(), kOutOfRangeCount);
    const auto reference_error = MakeError(MwComBindingError::kLogicErrorInvalidInstanceSpecifier);

    for (const score::result::ErrorCode raw_code : kOutOfRangeCodes)
    {
        SCOPED_TRACE(raw_code);
        const auto err = MakeError(static_cast<MwComBindingError>(raw_code), kCustomUserMessage);
        const score::result::Error foreign_same_code{raw_code, kForeignDomain, kEmptyUserMessage};

        EXPECT_EQ(*err, raw_code);
        EXPECT_EQ(err, MakeError(static_cast<MwComBindingError>(raw_code)));
        EXPECT_NE(err, foreign_same_code);
        EXPECT_EQ(err.Message(), kUnknownErrorMessage);
        EXPECT_EQ(err.UserMessage(), kCustomUserMessage);
        EXPECT_NE(err, reference_error);
    }
}

}  // namespace
}  // namespace score::gateway_ipc_binding
