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
#ifndef SCORE_SOCOM_IMPL_SERVICE_IDENTIFIER_H
#define SCORE_SOCOM_IMPL_SERVICE_IDENTIFIER_H

#include "score/socom/service_interface_identifier.h"

namespace score::socom
{

/// Service instance identification pair used to prevent duplicate server connector registrations.
struct ServiceInstanceIdentifier final
{
    ServiceInterfaceIdentifier interface;
    ServiceInstance instance;
};

bool operator<(const ServiceInstanceIdentifier& lhs, const ServiceInstanceIdentifier& rhs);

}  // namespace score::socom

#endif  // SCORE_SOCOM_IMPL_SERVICE_IDENTIFIER_H
