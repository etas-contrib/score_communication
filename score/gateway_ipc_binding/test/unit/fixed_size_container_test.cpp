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

#include "score/gateway_ipc_binding/fixed_size_container.h"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <new>
#include <type_traits>
#include <utility>

namespace score::gateway_ipc_binding
{
namespace
{

constexpr std::size_t kZeroCapacity{0U};
constexpr std::size_t kSmallCapacity{4U};
constexpr std::size_t kByteCapacity{8U};
constexpr std::size_t kSingleCount{1U};
constexpr std::size_t kPairCount{2U};
constexpr std::size_t kAlmostFullCount{3U};
constexpr std::size_t kCorruptedOverreadOffset{5U};
constexpr std::size_t kGuardArenaSlots{3U};

constexpr std::byte kDirtyStorageByte{0xAAU};
constexpr std::uint8_t kZeroByte{0x00U};
constexpr std::uint8_t kLowByte{0x10U};
constexpr std::uint8_t kMidByte{0x22U};
constexpr std::uint8_t kMaxSignedPositiveByte{0x7FU};
constexpr std::uint8_t kMinHighBitByte{0x80U};
constexpr std::uint8_t kAlmostMaxByte{0xFEU};
constexpr std::uint8_t kMaxUnsignedByte{0xFFU};
constexpr std::uint8_t kTrailingGarbageA{0xAAU};
constexpr std::uint8_t kTrailingGarbageB{0x55U};

constexpr std::uint32_t kZeroWord{0x00000000U};
constexpr std::uint32_t kWord0{0x01020304U};
constexpr std::uint32_t kWord1{0x7FFFFFFFU};
constexpr std::uint32_t kWord2{0x80000000U};
constexpr std::uint32_t kWord3{0xFFFFFFFFU};

struct TriviallyCopyableRecord
{
    std::uint16_t service_id;
    std::uint32_t max_payload_size;
};

struct TrackedElement
{
    std::uint32_t value;
};

int g_tracked_element_comparisons{0};

bool operator==(const TrackedElement lhs, const TrackedElement rhs) noexcept
{
    ++g_tracked_element_comparisons;
    return lhs.value == rhs.value;
}

using ByteContainer = FixedSizeContainer<std::uint8_t, kSmallCapacity>;
using WordContainer = FixedSizeContainer<std::uint32_t, kSmallCapacity>;
using ZeroCapContainer = FixedSizeContainer<std::uint8_t, kZeroCapacity>;
using TrackedContainer = FixedSizeContainer<TrackedElement, kSmallCapacity>;

static_assert(std::is_trivially_copyable_v<FixedSizeContainer<std::byte, kByteCapacity>>);
static_assert(std::is_trivially_copyable_v<WordContainer>);
static_assert(std::is_trivially_copyable_v<ZeroCapContainer>);
static_assert(std::is_trivially_copyable_v<FixedSizeContainer<TriviallyCopyableRecord, kSmallCapacity>>);
static_assert(std::is_trivially_copyable_v<TrackedContainer>);

static_assert(WordContainer::kMaxSize == kSmallCapacity);
static_assert(sizeof(WordContainer::data) == kSmallCapacity * sizeof(std::uint32_t));
static_assert(ZeroCapContainer::kMaxSize == kZeroCapacity);

// NOLINTNEXTLINE(modernize-avoid-c-arrays): testing C-array constructor SFINAE constraints
static_assert(std::is_constructible_v<WordContainer, const std::uint32_t (&)[kSingleCount]>);
// NOLINTNEXTLINE(modernize-avoid-c-arrays): testing C-array constructor SFINAE constraints
static_assert(std::is_constructible_v<WordContainer, const std::uint32_t (&)[kSmallCapacity]>);
// NOLINTNEXTLINE(modernize-avoid-c-arrays): testing C-array constructor SFINAE constraints
static_assert(!std::is_constructible_v<WordContainer, const std::uint32_t (&)[kSmallCapacity + 1U]>);
// NOLINTNEXTLINE(modernize-avoid-c-arrays): testing explicit C-array constructor
static_assert(!std::is_convertible_v<const std::uint32_t (&)[kSingleCount], WordContainer>);
// NOLINTNEXTLINE(modernize-avoid-c-arrays): testing noexcept on C-array constructor
static_assert(std::is_nothrow_constructible_v<WordContainer, const std::uint32_t (&)[kSingleCount]>);

static_assert(noexcept(std::declval<const ByteContainer&>() == std::declval<const ByteContainer&>()));
static_assert(noexcept(std::declval<const ByteContainer&>() != std::declval<const ByteContainer&>()));

// Compile-time constexpr equality/inequality verification (C1).
constexpr ByteContainer kConstexprEmptyA{};
constexpr ByteContainer kConstexprEmptyB{};
static_assert(kConstexprEmptyA.Empty());
static_assert(kConstexprEmptyA == kConstexprEmptyB);
static_assert(!(kConstexprEmptyA != kConstexprEmptyB));

constexpr bool CheckConstexprContainerEquality() noexcept
{
    ByteContainer lhs{};
    lhs.size = kPairCount;
    lhs.data[0U] = kMaxSignedPositiveByte;
    lhs.data[1U] = kMinHighBitByte;
    lhs.data[2U] = kTrailingGarbageA;

    ByteContainer rhs{};
    rhs.size = kPairCount;
    rhs.data[0U] = kMaxSignedPositiveByte;
    rhs.data[1U] = kMinHighBitByte;
    rhs.data[2U] = kTrailingGarbageB;

    ByteContainer corrupted{};
    corrupted.size = kSmallCapacity + 1U;

    return (lhs == rhs) && !(lhs != rhs) && !(lhs == corrupted) && (lhs != corrupted) && !(corrupted == corrupted) &&
           (corrupted != corrupted);
}
static_assert(CheckConstexprContainerEquality());

TEST(FixedSizeContainerTest, DefaultAndValueInitializationZeroSizeAndStorage)
{
    const ByteContainer unbraced;
    EXPECT_EQ(unbraced.size, kZeroCapacity);
    EXPECT_TRUE(unbraced.Empty());
    EXPECT_TRUE(noexcept(unbraced.Empty()));

    const ByteContainer braced{};
    EXPECT_EQ(braced.size, kZeroCapacity);
    EXPECT_TRUE(braced.Empty());
    ASSERT_EQ(braced.data.size(), kSmallCapacity);
    for (std::size_t i{0U}; i < braced.data.size(); ++i)
    {
        SCOPED_TRACE(i);
        EXPECT_EQ(braced.data.at(i), kZeroByte);
    }

    alignas(ByteContainer) std::array<std::byte, sizeof(ByteContainer)> dirty_storage{};
    dirty_storage.fill(kDirtyStorageByte);
    auto* const dirty_default = ::new (static_cast<void*>(dirty_storage.data())) ByteContainer;
    EXPECT_EQ(dirty_default->size, kZeroCapacity);
    EXPECT_TRUE(dirty_default->Empty());
    ASSERT_EQ(dirty_default->data.size(), kSmallCapacity);
    for (std::size_t i{0U}; i < dirty_default->data.size(); ++i)
    {
        SCOPED_TRACE(i);
        EXPECT_EQ(dirty_default->data.at(i), kZeroByte);
    }
    dirty_default->~ByteContainer();

    const ZeroCapContainer zero_cap{};
    EXPECT_EQ(zero_cap.size, kZeroCapacity);
    EXPECT_TRUE(zero_cap.Empty());
}

TEST(FixedSizeContainerTest, ArrayConstructionCopiesElementsAndZeroesTrailingSlots)
{
    alignas(WordContainer) std::array<std::byte, sizeof(WordContainer)> dirty_storage{};

    dirty_storage.fill(kDirtyStorageByte);
    // NOLINTNEXTLINE(modernize-avoid-c-arrays): testing C-array constructor
    const std::uint32_t one_elem[kSingleCount] = {kWord2};
    auto* const single = ::new (static_cast<void*>(dirty_storage.data())) WordContainer(one_elem);
    EXPECT_EQ(single->size, kSingleCount);
    EXPECT_FALSE(single->Empty());
    EXPECT_EQ(single->data[0U], kWord2);
    EXPECT_EQ(single->data[1U], kZeroWord);
    EXPECT_EQ(single->data[2U], kZeroWord);
    EXPECT_EQ(single->data[3U], kZeroWord);
    single->~WordContainer();

    dirty_storage.fill(kDirtyStorageByte);
    // NOLINTNEXTLINE(modernize-avoid-c-arrays): testing C-array constructor
    const std::uint32_t three_elems[kAlmostFullCount] = {kWord0, kWord1, kWord2};
    auto* const almost_full = ::new (static_cast<void*>(dirty_storage.data())) WordContainer(three_elems);
    EXPECT_EQ(almost_full->size, kAlmostFullCount);
    EXPECT_FALSE(almost_full->Empty());
    EXPECT_EQ(almost_full->data[0U], kWord0);
    EXPECT_EQ(almost_full->data[1U], kWord1);
    EXPECT_EQ(almost_full->data[2U], kWord2);
    EXPECT_EQ(almost_full->data[3U], kZeroWord);
    almost_full->~WordContainer();

    dirty_storage.fill(kDirtyStorageByte);
    // NOLINTNEXTLINE(modernize-avoid-c-arrays): testing C-array constructor
    const std::uint32_t four_elems[kSmallCapacity] = {kWord0, kWord1, kWord2, kWord3};
    auto* const full = ::new (static_cast<void*>(dirty_storage.data())) WordContainer(four_elems);
    EXPECT_EQ(full->size, kSmallCapacity);
    EXPECT_FALSE(full->Empty());
    EXPECT_EQ(full->data[0U], kWord0);
    EXPECT_EQ(full->data[1U], kWord1);
    EXPECT_EQ(full->data[2U], kWord2);
    EXPECT_EQ(full->data[3U], kWord3);
    full->~WordContainer();
}

TEST(FixedSizeContainerTest, InitializerListConstructionAcrossCapacitySeams)
{
    alignas(WordContainer) std::array<std::byte, sizeof(WordContainer)> dirty_storage{};

    dirty_storage.fill(kDirtyStorageByte);
    const std::initializer_list<std::uint32_t> empty_init{};
    auto* const empty_list = ::new (static_cast<void*>(dirty_storage.data())) WordContainer(empty_init);
    EXPECT_EQ(empty_list->size, kZeroCapacity);
    EXPECT_TRUE(empty_list->Empty());
    ASSERT_EQ(empty_list->data.size(), kSmallCapacity);
    for (std::size_t i{0U}; i < empty_list->data.size(); ++i)
    {
        SCOPED_TRACE(i);
        EXPECT_EQ(empty_list->data.at(i), kZeroWord);
    }
    empty_list->~WordContainer();

    dirty_storage.fill(kDirtyStorageByte);
    auto* const one_list = ::new (static_cast<void*>(dirty_storage.data())) WordContainer{kWord1};
    EXPECT_EQ(one_list->size, kSingleCount);
    EXPECT_FALSE(one_list->Empty());
    EXPECT_EQ(one_list->data[0U], kWord1);
    EXPECT_EQ(one_list->data[1U], kZeroWord);
    EXPECT_EQ(one_list->data[2U], kZeroWord);
    EXPECT_EQ(one_list->data[3U], kZeroWord);
    one_list->~WordContainer();

    dirty_storage.fill(kDirtyStorageByte);
    auto* const three_list = ::new (static_cast<void*>(dirty_storage.data())) WordContainer{kWord0, kWord1, kWord2};
    EXPECT_EQ(three_list->size, kAlmostFullCount);
    EXPECT_FALSE(three_list->Empty());
    EXPECT_EQ(three_list->data[0U], kWord0);
    EXPECT_EQ(three_list->data[1U], kWord1);
    EXPECT_EQ(three_list->data[2U], kWord2);
    EXPECT_EQ(three_list->data[3U], kZeroWord);
    three_list->~WordContainer();

    const WordContainer full_list{kZeroWord, kWord1, kWord2, kWord3};
    EXPECT_EQ(full_list.size, kSmallCapacity);
    EXPECT_FALSE(full_list.Empty());
    EXPECT_EQ(full_list.data[0U], kZeroWord);
    EXPECT_EQ(full_list.data[1U], kWord1);
    EXPECT_EQ(full_list.data[2U], kWord2);
    EXPECT_EQ(full_list.data[3U], kWord3);
}

TEST(FixedSizeContainerTest, EqualityAndInequalityRespectActivePrefixSignBitAndCorruptedSize)
{
    ByteContainer lhs{kLowByte, kMaxSignedPositiveByte};
    ByteContainer rhs{kLowByte, kMaxSignedPositiveByte};

    // Mutate inactive trailing bytes [size..kMaxSize) to verify only active prefix participates.
    lhs.data[2U] = kTrailingGarbageA;
    lhs.data[3U] = kMaxUnsignedByte;
    rhs.data[2U] = kZeroByte;
    rhs.data[3U] = kTrailingGarbageB;
    EXPECT_TRUE(lhs == rhs);
    EXPECT_FALSE(lhs != rhs);

    // Empty containers with different backing bytes compare equal.
    ByteContainer empty_lhs{};
    ByteContainer empty_rhs{};
    empty_lhs.data = {kTrailingGarbageA, kMaxUnsignedByte, kMinHighBitByte, kLowByte};
    empty_rhs.data = {kZeroByte, kTrailingGarbageB, kMaxSignedPositiveByte, kMidByte};
    EXPECT_TRUE(empty_lhs == empty_rhs);
    EXPECT_FALSE(empty_lhs != empty_rhs);

    // Different active lengths with identical backing bytes compare unequal.
    ByteContainer short_prefix{kLowByte, kMidByte, kMaxSignedPositiveByte};
    const ByteContainer long_prefix{kLowByte, kMidByte, kMaxSignedPositiveByte};
    short_prefix.size = kPairCount;
    EXPECT_FALSE(short_prefix == long_prefix);
    EXPECT_TRUE(short_prefix != long_prefix);

    // Sign-bit seam (0x7F vs 0x80) at index 0, index size - 1, and index kMaxSize - 1.
    const ByteContainer first_pos{kMaxSignedPositiveByte, kLowByte, kMidByte};
    const ByteContainer first_neg{kMinHighBitByte, kLowByte, kMidByte};
    EXPECT_FALSE(first_pos == first_neg);
    EXPECT_TRUE(first_pos != first_neg);

    const ByteContainer tail_pos{kZeroByte, kMaxUnsignedByte, kMaxSignedPositiveByte};
    const ByteContainer tail_neg{kZeroByte, kMaxUnsignedByte, kMinHighBitByte};
    EXPECT_FALSE(tail_pos == tail_neg);
    EXPECT_TRUE(tail_pos != tail_neg);

    const ByteContainer full_a{kZeroByte, kMaxSignedPositiveByte, kMinHighBitByte, kAlmostMaxByte};
    const ByteContainer full_b{kZeroByte, kMaxSignedPositiveByte, kMinHighBitByte, kMaxUnsignedByte};
    EXPECT_FALSE(full_a == full_b);
    EXPECT_TRUE(full_a != full_b);

    // Corrupted shared-memory size > kMaxSize must return false without reading past kMaxSize - 1.
    std::array<ByteContainer, kGuardArenaSlots> corrupted_lhs_arena{};
    std::array<ByteContainer, kGuardArenaSlots> corrupted_rhs_arena{};

    corrupted_lhs_arena[0U].size = kSmallCapacity + 1U;
    corrupted_rhs_arena[0U].size = kSmallCapacity;
    EXPECT_FALSE(corrupted_lhs_arena[0U] == corrupted_rhs_arena[0U]);
    EXPECT_TRUE(corrupted_lhs_arena[0U] != corrupted_rhs_arena[0U]);
    EXPECT_FALSE(corrupted_rhs_arena[0U] == corrupted_lhs_arena[0U]);
    EXPECT_TRUE(corrupted_rhs_arena[0U] != corrupted_lhs_arena[0U]);

    corrupted_lhs_arena[0U].size = kSmallCapacity + 1U;
    corrupted_rhs_arena[0U].size = kSmallCapacity + 1U;
    EXPECT_FALSE(corrupted_lhs_arena[0U] == corrupted_rhs_arena[0U]);
    EXPECT_TRUE(corrupted_lhs_arena[0U] != corrupted_rhs_arena[0U]);

    corrupted_lhs_arena[0U].size = kSmallCapacity + kCorruptedOverreadOffset;
    corrupted_rhs_arena[0U].size = kSmallCapacity + kCorruptedOverreadOffset;
    EXPECT_FALSE(corrupted_lhs_arena[0U] == corrupted_rhs_arena[0U]);
    EXPECT_TRUE(corrupted_lhs_arena[0U] != corrupted_rhs_arena[0U]);

    // Verify active-prefix comparison touches only [0..size) and corrupted size > kMaxSize
    // touches zero elements.
    TrackedContainer tracked_prefix_lhs{TrackedElement{kWord0}, TrackedElement{kWord1}};
    TrackedContainer tracked_prefix_rhs{TrackedElement{kWord0}, TrackedElement{kWord1}};
    tracked_prefix_lhs.data[2U] = TrackedElement{kWord2};
    tracked_prefix_rhs.data[2U] = TrackedElement{kWord3};
    g_tracked_element_comparisons = 0;
    EXPECT_TRUE(tracked_prefix_lhs == tracked_prefix_rhs);
    EXPECT_EQ(g_tracked_element_comparisons, static_cast<int>(kPairCount));

    std::array<TrackedContainer, kGuardArenaSlots> tracked_lhs_arena{};
    std::array<TrackedContainer, kGuardArenaSlots> tracked_rhs_arena{};
    tracked_lhs_arena[0U].size = kSmallCapacity + kCorruptedOverreadOffset;
    tracked_rhs_arena[0U].size = kSmallCapacity + kCorruptedOverreadOffset;

    g_tracked_element_comparisons = 0;
    EXPECT_FALSE(tracked_lhs_arena[0U] == tracked_rhs_arena[0U]);
    EXPECT_EQ(g_tracked_element_comparisons, 0);
    EXPECT_TRUE(tracked_lhs_arena[0U] != tracked_rhs_arena[0U]);
}

}  // namespace
}  // namespace score::gateway_ipc_binding
