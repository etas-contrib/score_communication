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
#include "score/socom/payload.h"
#include "score/socom/vector_payload.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <memory>
#include <type_traits>
#include <utility>

namespace score::socom
{
namespace
{

static_assert(std::is_move_assignable<Payload>::value);
static_assert(std::is_move_constructible<Payload>::value);
static_assert(!std::is_copy_assignable<Payload>::value);
static_assert(!std::is_copy_constructible<Payload>::value);

template <typename SpanType, typename ContType>
void CheckSpan(const SpanType& span, const ContType& cont)
{
    ASSERT_EQ(cont.size(), span.size());
    EXPECT_TRUE(std::equal(std::begin(cont), std::end(cont), std::begin(span)));
}

void CheckPayload(const Payload& payload, const VectorBuffer& cont)
{
    CheckSpan(payload.Data(), cont);
}

TEST(PayloadTest, NoPayloadConstruct)
{
    EXPECT_EQ(0U, EmptyPayload().Data().size());
}

TEST(PayloadTest, NoPayloadMoveConstruct)
{
    const Payload copy{EmptyPayload()};

    EXPECT_EQ(EmptyPayload(), copy);
    EXPECT_EQ(0U, copy.Data().size());
}

TEST(PayloadTest, UserDataCanBeRetrievedAfterMovingPayload)
{
    struct UserData
    {
        std::unique_ptr<int> value;
    };

    Payload payload{Payload::Span{}, UserData{std::make_unique<int>(42)}};
    ASSERT_NE(nullptr, payload.GetUserData<UserData>());
    EXPECT_EQ(42, *payload.GetUserData<UserData>()->value);
    EXPECT_EQ(nullptr, payload.GetUserData<int>());

    Payload moved_payload{std::move(payload)};
    ASSERT_NE(nullptr, moved_payload.GetUserData<UserData>());
    EXPECT_EQ(42, *moved_payload.GetUserData<UserData>()->value);
    // NOLINTNEXTLINE(bugprone-use-after-move): intentionally verifying moved-from payload drops user data
    EXPECT_EQ(nullptr, payload.GetUserData<UserData>());
}

TEST(PayloadTest, DefaultConstructedPayloadHasNoData)
{
    const Payload payload{};

    EXPECT_EQ(0U, payload.Data().size());
}

TEST(PayloadTest, VectorPayloadConstructInitializerList)
{
    const auto payload = MakeVectorPayload({std::byte{1U}, std::byte{2U}, std::byte{3U}, std::byte{4U}, std::byte{5U}});
    CheckPayload(payload, MakeVectorBuffer(1U, 2U, 3U, 4U, 5U));
}

TEST(PayloadTest, VectorPayloadConstructVectorLVR)
{
    const auto temp_buffer = MakeVectorBuffer(1U, 2U, 3U, 4U, 5U);
    const auto payload = MakeVectorPayload(temp_buffer);
    CheckPayload(payload, temp_buffer);
}

TEST(PayloadTest, OperatorEqual)
{
    const auto payload0 = MakeVectorPayload(MakeVectorBuffer(1U, 2U, 3U, 4U, 5U));
    const auto payload0_same = MakeVectorPayload(MakeVectorBuffer(1U, 2U, 3U, 4U, 5U));
    const auto payload1 = MakeVectorPayload(MakeVectorBuffer(1U, 2U, 3U, 32U, 43U, 43U));
    const auto payload2 = MakeVectorPayload(MakeVectorBuffer(1U, 2U, 2U, 32U, 43U, 43U));
    const auto payload3 = MakeVectorPayload({});

    EXPECT_EQ(payload0, payload0);
    EXPECT_EQ(payload0, payload0_same);
    EXPECT_EQ(payload1, payload1);
    EXPECT_EQ(payload2, payload2);
    EXPECT_EQ(payload3, payload3);
    EXPECT_NE(payload0, payload1);
    EXPECT_NE(payload0, payload2);
    EXPECT_NE(payload0, payload3);
    EXPECT_NE(payload1, payload2);
    EXPECT_NE(payload1, payload3);
    EXPECT_NE(payload2, payload3);
}

TEST(PayloadTest, UserDataDestructorRunsWhenPayloadIsDestroyed)
{
    struct UserData
    {
        explicit UserData(std::size_t& destroyed_count_ref) noexcept : destroyed_count{&destroyed_count_ref} {}
        UserData(const UserData&) = delete;
        UserData(UserData&& other) noexcept : destroyed_count{std::exchange(other.destroyed_count, nullptr)} {}
        UserData& operator=(const UserData&) = delete;
        UserData& operator=(UserData&&) = delete;
        ~UserData() noexcept
        {
            if (destroyed_count != nullptr)
            {
                ++(*destroyed_count);
            }
        }

        std::size_t* destroyed_count;
    };

    std::size_t destroyed_count{0U};
    {
        const Payload payload{Payload::Span{}, UserData{destroyed_count}};
        EXPECT_EQ(0U, destroyed_count);
    }
    EXPECT_EQ(1U, destroyed_count);
}

TEST(PayloadTest, WritablePayloadSetSizeReducesDataSize)
{
    auto payload = MakeWritableVectorPayload(100U);
    EXPECT_EQ(100U, payload.Data().size());

    const bool result = payload.Shrink(50U);
    EXPECT_TRUE(result);
    EXPECT_EQ(50U, payload.Data().size());
}

TEST(PayloadTest, WritablePayloadCanCarryUserData)
{
    struct UserData
    {
        int value;
    };

    WritablePayload payload{Payload::WritableSpan{}, UserData{42}};
    ASSERT_NE(nullptr, payload.GetUserData<UserData>());
    EXPECT_EQ(42, payload.GetUserData<UserData>()->value);
}

TEST(PayloadTest, WritablePayloadSetSizeReturnsFalseWhenIncreasingSize)
{
    auto payload = MakeWritableVectorPayload(50U);
    EXPECT_EQ(50U, payload.Data().size());

    const bool result = payload.Shrink(100U);
    EXPECT_FALSE(result);
    EXPECT_EQ(50U, payload.Data().size());
}

TEST(PayloadTest, WritablePayloadSetSizeWithZero)
{
    auto payload = MakeWritableVectorPayload(100U);
    EXPECT_EQ(100U, payload.Data().size());

    const bool result = payload.Shrink(0U);
    EXPECT_TRUE(result);
    EXPECT_EQ(0U, payload.Data().size());
}

TEST(PayloadTest, WritablePayloadSetSizeToSameSizeSucceeds)
{
    auto payload = MakeWritableVectorPayload(100U);
    EXPECT_EQ(100U, payload.Data().size());

    const bool result = payload.Shrink(100U);
    EXPECT_TRUE(result);
    EXPECT_EQ(100U, payload.Data().size());
}

TEST(PayloadTest, WritablePayloadSetSizeMultipleTimes)
{
    auto payload = MakeWritableVectorPayload(100U);

    EXPECT_TRUE(payload.Shrink(80U));
    EXPECT_EQ(80U, payload.Data().size());

    EXPECT_TRUE(payload.Shrink(50U));
    EXPECT_EQ(50U, payload.Data().size());

    EXPECT_TRUE(payload.Shrink(25U));
    EXPECT_EQ(25U, payload.Data().size());

    EXPECT_FALSE(payload.Shrink(30U));
    EXPECT_EQ(25U, payload.Data().size());
}

TEST(PayloadTest, WritablePayloadWritableDataAndDataShareTheBuffer)
{
    auto payload = MakeWritableVectorPayload(100U);

    EXPECT_TRUE(payload.Shrink(50U));
    EXPECT_EQ(payload.Data().data(), payload.WritableData().data());
    EXPECT_EQ(50U, payload.WritableData().size());
}

TEST(PayloadTest, WritablePayloadMoveAssignedFromWritablePayloadHasWritableData)
{
    auto payload = MakeWritableVectorPayload(32U);

    payload = MakeWritableVectorPayload(16U);

    EXPECT_EQ(payload.Data().data(), payload.WritableData().data());
    EXPECT_EQ(16U, payload.WritableData().size());
}

TEST(PayloadTest, WritablePayloadMoveAssignedFromReadOnlyPayloadHasNoWritableData)
{
    auto payload = MakeWritableVectorPayload(32U);

    static_cast<Payload&>(payload) = MakeVectorPayload(MakeVectorBuffer(1U, 2U, 3U));

    EXPECT_EQ(3U, payload.Data().size());
    EXPECT_EQ(0U, payload.WritableData().size());
}

}  // namespace
}  // namespace score::socom
