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
#ifndef SCORE_GATEWAY_IPC_BINDING_IMPL_SOMEIPD_SERVICE_H
#define SCORE_GATEWAY_IPC_BINDING_IMPL_SOMEIPD_SERVICE_H

#include "score/gateway_ipc_binding/fixed_size_container.h"
#include "score/mw/com/types.h"

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace score::gateway_ipc_binding::mw_com
{

/// \brief Largest gateway configuration AddServiceConfiguration carries (65536 bytes).
inline constexpr std::size_t kMaxServiceConfigurationSize{64U * 1024U};

/// \brief Payload size of one bridged event sent from gatewayd to someipd.
/// \details Trivially copyable wire entry pairing the bridged service's `service_id` and
///          `MwComEventId` (`event_id`) with its configured `max_payload_size`.
struct BridgedEventSize
{
    std::uint16_t service_id;
    std::uint16_t event_id;
    std::uint32_t max_payload_size;
};

constexpr bool operator==(const BridgedEventSize& lhs, const BridgedEventSize& rhs) noexcept
{
    return (lhs.service_id == rhs.service_id) && (lhs.event_id == rhs.event_id) &&
           (lhs.max_payload_size == rhs.max_payload_size);
}

constexpr bool operator!=(const BridgedEventSize& lhs, const BridgedEventSize& rhs) noexcept
{
    return !(lhs == rhs);
}

/// \brief One entry per consumer event of gatewayd (capacity 1024 entries).
using BridgedEventSizes = FixedSizeContainer<BridgedEventSize, 1024U>;

/// \brief AddServiceConfiguration argument: the services of one gatewayd.
/// \details Trivially copyable aggregate carrying raw gateway configuration bytes and consumer
///          event payload sizes across LoLa method shared memory.
struct ServiceConfiguration
{
    /// \brief The gateway configuration of gatewayd. The binding does not read it.
    FixedSizeContainer<std::byte, kMaxServiceConfigurationSize> gateway_config;
    BridgedEventSizes event_sizes;
};

constexpr bool operator==(const ServiceConfiguration& lhs, const ServiceConfiguration& rhs) noexcept
{
    return (lhs.gateway_config == rhs.gateway_config) && (lhs.event_sizes == rhs.event_sizes);
}

constexpr bool operator!=(const ServiceConfiguration& lhs, const ServiceConfiguration& rhs) noexcept
{
    return !(lhs == rhs);
}

/// \brief `mw::com` service interface representing the `someipd` daemon itself.
///
/// \details Unlike the bridged SOME/IP services, which are transported with `GenericSkeleton` and
///          `GenericProxy`, this interface is typed: its content is defined by this repository and
///          not by a customer's SOME/IP deployment.
///
///          The presence of an offered instance is the peer-liveness signal. Its
///          AddServiceConfiguration method hands someipd the services of one gatewayd. Every
///          element declared here MUST have a matching entry in the `mw_com_config.json` of
///          both daemons.
template <typename Trait>
class SomeipdServiceInterface : public Trait::Base
{
  public:
    using Trait::Base::Base;

    typename Trait::template Method<bool(ServiceConfiguration)> add_service_configuration{*this,
                                                                                          "AddServiceConfiguration"};
};

/// \brief Consumer side of SomeipdServiceInterface, owned by `gatewayd`.
using SomeipdServiceProxy = score::mw::com::AsProxy<SomeipdServiceInterface>;

/// \brief Provider side of SomeipdServiceInterface, owned by `someipd`.
using SomeipdServiceSkeleton = score::mw::com::AsSkeleton<SomeipdServiceInterface>;

/// \brief `serviceTypeName` that the `mw_com_config.json` of both daemons must use for
///        SomeipdServiceInterface.
inline constexpr std::string_view kSomeipdServiceTypeName{"/score/someip/SomeipdService"};

}  // namespace score::gateway_ipc_binding::mw_com

#endif  // SCORE_GATEWAY_IPC_BINDING_IMPL_SOMEIPD_SERVICE_H
