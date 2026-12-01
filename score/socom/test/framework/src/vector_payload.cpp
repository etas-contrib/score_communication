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
#include "score/socom/vector_payload.h"

#include <utility>

namespace score::socom
{

Payload MakeVectorPayload(VectorBuffer buffer)
{
    auto buf = VectorBuffer(std::move(buffer));
    const auto span = Payload::Span{buf};
    return Payload{span, std::move(buf)};
}

WritablePayload MakeWritableVectorPayload(std::size_t size)
{
    auto buf = VectorBuffer(size);
    const auto span = WritablePayload::WritableSpan{buf};
    return WritablePayload{span, std::move(buf)};
}

Payload ClonePayload(const Payload& p)
{
    const auto data = p.Data();
    return MakeVectorPayload(VectorBuffer{data.begin(), data.end()});
}

}  // namespace score::socom
