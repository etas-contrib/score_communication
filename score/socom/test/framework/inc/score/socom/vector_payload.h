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
#ifndef SCORE_SOCOM_TEST_FRAMEWORK_VECTOR_PAYLOAD_H
#define SCORE_SOCOM_TEST_FRAMEWORK_VECTOR_PAYLOAD_H

#include "score/socom/payload.h"

#include <cstddef>
#include <type_traits>
#include <vector>

namespace score::socom
{

using VectorBuffer = std::vector<Payload::Byte>;

template <typename... Ts>
VectorBuffer MakeVectorBuffer(Ts... args)
{
    static_assert((std::is_unsigned_v<Ts> && ...), "All arguments must be unsigned integral types.");
    return {static_cast<Payload::Byte>(args)...};
}

Payload MakeVectorPayload(VectorBuffer buffer);

WritablePayload MakeWritableVectorPayload(std::size_t size);

Payload ClonePayload(const Payload& p);

}  // namespace score::socom

#endif  // SCORE_SOCOM_TEST_FRAMEWORK_VECTOR_PAYLOAD_H
