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

#include <algorithm>

namespace score::socom
{

namespace detail
{

bool PayloadImpl::operator==(const PayloadImpl& other) const noexcept
{
    return std::equal(data_.begin(), data_.end(), other.data_.begin(), other.data_.end());
}

}  // namespace detail

Payload EmptyPayload()
{
    return Payload{Payload::Span{}};
}

}  // namespace score::socom
