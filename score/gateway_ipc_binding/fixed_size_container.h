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
#ifndef SCORE_GATEWAY_IPC_BINDING_FIXED_SIZE_CONTAINER_H
#define SCORE_GATEWAY_IPC_BINDING_FIXED_SIZE_CONTAINER_H

#include <score/assert.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <initializer_list>
#include <iterator>
#include <type_traits>

namespace score::gateway_ipc_binding
{

/// \brief Trivially copyable fixed-capacity container with explicit element count for IPC wire data.
/// \tparam T Element type stored in data (must be trivially copyable for shared-memory transport).
/// \tparam MaxSize Maximum number of elements of type T that data can hold.
///
/// \details Invariants:
///          - Both default initialization and value initialization set `size` to `0` and
///            value-initialize all `MaxSize` elements of `data`.
///          - Array and `std::initializer_list` (`initializer_list.size() <= MaxSize`) constructors
///            copy input elements into `data[0..size-1]` and value-initialize trailing elements
///            `data[size..MaxSize-1]`.
///          - `operator==` and `operator!=` guard against corrupted shared-memory headers: if
///            `lhs.size > MaxSize || rhs.size > MaxSize`, `operator==` returns `false` (and
///            `operator!=` returns `true`) without reading past `data[MaxSize - 1]`; otherwise
///            elements `[0..size-1]` are compared.
/// \note score::cpp::inplace_vector is not trivially copyable because of its non-trivial special
///       members, which makes it unsuitable for shared-memory IPC payloads.
template <typename T, std::size_t MaxSize>
struct FixedSizeContainer
{
    std::size_t size{0U};
    std::array<T, MaxSize> data{};
    static constexpr std::size_t kMaxSize{MaxSize};

    constexpr FixedSizeContainer() noexcept = default;

    template <std::size_t N, typename = std::enable_if_t<N <= MaxSize>>
    // NOLINTNEXTLINE(modernize-avoid-c-arrays): intentional C-array constructor overload for wire-buffer initialization
    explicit FixedSizeContainer(const T (&arr)[N]) noexcept(std::is_nothrow_default_constructible_v<T> &&
                                                            std::is_nothrow_copy_assignable_v<T>)
        : size{N}, data{}
    {
        std::copy_n(std::cbegin(arr), N, data.begin());
    }

    FixedSizeContainer(std::initializer_list<T> initializer_list)
        : size{std::min(initializer_list.size(), MaxSize)}, data{}
    {
        SCORE_LANGUAGE_FUTURECPP_ASSERT(initializer_list.size() <= MaxSize);
        std::copy_n(initializer_list.begin(), size, data.begin());
    }

    [[nodiscard]] constexpr bool Empty() const noexcept
    {
        return size == 0U;
    }
};

template <typename T, std::size_t MaxSize>
constexpr bool operator==(const FixedSizeContainer<T, MaxSize>& lhs, const FixedSizeContainer<T, MaxSize>& rhs) noexcept
{
    if ((lhs.size > MaxSize) || (rhs.size > MaxSize) || (lhs.size != rhs.size))
    {
        return false;
    }
    for (std::size_t i = 0U; i < lhs.size; ++i)
    {
        if (!(lhs.data.at(i) == rhs.data.at(i)))
        {
            return false;
        }
    }
    return true;
}

template <typename T, std::size_t MaxSize>
constexpr bool operator!=(const FixedSizeContainer<T, MaxSize>& lhs, const FixedSizeContainer<T, MaxSize>& rhs) noexcept
{
    return !(lhs == rhs);
}

}  // namespace score::gateway_ipc_binding

#endif  // SCORE_GATEWAY_IPC_BINDING_FIXED_SIZE_CONTAINER_H
