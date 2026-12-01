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
#include "score/gateway_ipc_binding/impl/sample_layout.h"

#include <score/assert.hpp>

#include <array>
#include <cstring>
#include <limits>

namespace score::gateway_ipc_binding::mw_com
{

std::size_t AddressedSampleSize(const EventConfig& event) noexcept
{
    constexpr std::size_t kMaxUnwrappedPayload{std::numeric_limits<std::size_t>::max() - kSamplePrefixSize};
    if (event.max_payload_size > kMaxUnwrappedPayload)
    {
        return std::numeric_limits<std::size_t>::max();
    }
    return kSamplePrefixSize + event.max_payload_size;
}

score::mw::com::DataTypeMetaInfo SampleMetaInfo(const EventConfig& event) noexcept
{
    return score::mw::com::DataTypeMetaInfo{SampleSize(event), kSampleAlignment};
}

void WritePayloadLength(std::byte* const sample_base, const std::size_t length) noexcept
{
    SCORE_LANGUAGE_FUTURECPP_ASSERT(sample_base != nullptr);
    SCORE_LANGUAGE_FUTURECPP_ASSERT(length <= kMaxPayloadLength);

    // The prefix is only ever read back by the peer binding on the same host, so native byte
    // order is the wire format. Zero the second 32-bit word deterministically because LoLa sample
    // slots are recycled and would otherwise carry the previous sample's bytes.
    const std::array<std::uint32_t, 2U> prefix{static_cast<std::uint32_t>(length), 0U};
    static_assert(sizeof(prefix) == kSamplePrefixSize);
    std::memcpy(sample_base, prefix.data(), sizeof(prefix));
}

std::size_t ReadPayloadLength(const std::byte* const sample_base) noexcept
{
    SCORE_LANGUAGE_FUTURECPP_ASSERT(sample_base != nullptr);

    std::uint32_t encoded{0U};
    std::memcpy(&encoded, sample_base, sizeof(encoded));
    return static_cast<std::size_t>(encoded);
}

}  // namespace score::gateway_ipc_binding::mw_com
