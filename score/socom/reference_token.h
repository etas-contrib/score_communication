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
#ifndef SCORE_SOCOM_REFERENCE_TOKEN_H
#define SCORE_SOCOM_REFERENCE_TOKEN_H

#include "score/socom/final_action.h"

#include <memory>

namespace score::socom
{

class DeadlockDetector;

using ReferenceToken = std::shared_ptr<FinalAction>;
using WeakReferenceToken = std::weak_ptr<FinalAction>;

}  // namespace score::socom

#endif  // SCORE_SOCOM_REFERENCE_TOKEN_H
