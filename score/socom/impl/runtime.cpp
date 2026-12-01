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
#include "score/socom/runtime.h"

#include "score/socom/impl/runtime_impl.h"

#include <memory>

namespace score::socom
{

Runtime::Uptr CreateRuntime()
{
    return std::make_unique<RuntimeImpl>();
}

}  // namespace score::socom
