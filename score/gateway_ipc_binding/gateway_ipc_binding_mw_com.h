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
#ifndef SCORE_GATEWAY_IPC_BINDING_GATEWAY_IPC_BINDING_MW_COM_H
#define SCORE_GATEWAY_IPC_BINDING_GATEWAY_IPC_BINDING_MW_COM_H

#include "score/gateway_ipc_binding/gateway_ipc_binding_client.h"
#include "score/gateway_ipc_binding/gateway_ipc_binding_server.h"
#include "score/socom/runtime.h"
#include "score/socom/service_interface_identifier.h"

#include <score/span.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

/// \brief `mw::com` (LoLa) based implementation of the Gateway IPC Binding.
///
/// \note Method calls on bridged services are not implemented because `GenericProxy` and
///       `GenericSkeleton` are event-only. Requested event updates are also not implemented
///       because LoLa has no pull API on the proxy side. Both are logged and ignored.
namespace score::gateway_ipc_binding::mw_com
{

/// \brief Bytes reserved at the front of every event sample for binding metadata.
inline constexpr std::size_t kSamplePrefixSize{8U};

/// \brief Alignment requested for every event sample.
inline constexpr std::size_t kSampleAlignment{8U};

/// \brief numberOfSampleSlots of every bridged event.
inline constexpr std::size_t kNumberOfSampleSlots{20U};

/// \brief Which side of a bridged service this peer implements.
enum class Role : std::uint8_t
{
    /// This peer consumes the service locally via SOCom and offers it via a GenericSkeleton.
    kProvider,
    /// This peer receives the service via a GenericProxy and offers it locally via SOCom.
    kConsumer,
};

/// \brief mw::com event ID. A separate type so it cannot be confused with a size.
enum class MwComEventId : std::uint16_t
{
};

/// \brief One event of a bridged service.
/// \details The position in ServiceConfig::events is the socom::EventId.
struct EventConfig
{
    /// \brief mw::com event name.
    std::string name;
    /// \brief MUST be unique within the service.
    MwComEventId id;
    /// \brief Largest payload this event can carry. For SOME/IP this includes the header.
    /// \details On a consumer, this sets the minimum accepted peer sample size (or 0 in someipd
    ///          when any peer sample size is accepted). On a provider in someipd,
    ///          AddServiceConfiguration overwrites this value with gatewayd's event size.
    std::size_t max_payload_size;
};

/// \brief One bridged service instance.
struct ServiceConfig
{
    /// \brief Bridged SOCom service type name.
    socom::ServiceInterfaceIdentifier interface;
    socom::ServiceInstance instance;
    /// \brief mw::com InstanceSpecifier for this bridged service.
    std::string instance_specifier;
    /// \brief mw::com service ID. MUST be unique per bridged service on the host.
    std::uint16_t service_id;
    /// \brief mw::com instance ID.
    std::uint16_t instance_id;
    Role role;
    /// \brief Events in socom::EventId order.
    std::vector<EventConfig> events;
    /// \brief max_sample_count passed to GenericProxyEvent::Subscribe on the consumer side.
    std::size_t max_sample_count;
};

/// \brief Bridged service instances. Owning value type, unbounded in size.
using ServiceConfigs = std::vector<ServiceConfig>;

/// \brief Sets up the bridged services of one AddServiceConfiguration call in someipd.
/// \details Applies received event payload sizes to `Role::kProvider` events (requiring a 1:1
///          match) and creates all bridged service bindings atomically:
///          - Rejects invalid service entries, missing/extra/duplicate event sizes, or any
///            `service_id` or `instance_specifier` already owned by an accepted configuration.
///          - Rejects a second invocation within the same `GatewayConfigHandler` call.
/// \return True if all services were set up; false on any error (rolling back bindings from this
///         call).
using AddBridgedServices = std::function<bool(const ServiceConfigs& services)>;

/// \brief Handles the gateway configuration that one gatewayd sends with AddServiceConfiguration.
/// \details Runs on an mw::com message-passing thread, serialized one call at a time:
///          - MUST NOT block waiting for an mw::com reply.
///          - Reconnecting calls with identical `gateway_config` bytes and the same set of
///            `event_sizes` entries (in any order) are accepted immediately without invoking this
///            handler.
/// \param gateway_config Bytes that gatewayd passed to CreateClient().
/// \param add_bridged_services Callable to set up the call's bridged services (at most once).
/// \return True to accept the call; false to destroy any bindings created during the call.
using GatewayConfigHandler = std::function<bool(score::cpp::span<const std::byte> gateway_config,
                                                const AddBridgedServices& add_bridged_services)>;

/// \brief Sample size derived from an EventConfig (`DataTypeMetaInfo::size`).
/// \details Rounds `kSamplePrefixSize + event.max_payload_size` up to `kSampleAlignment` (8).
///          Saturates to `std::numeric_limits<std::size_t>::max()` if the rounded size would
///          overflow `std::size_t`.
/// \param event Event configuration to size.
/// \return Byte size of one sample slot (saturated on `std::size_t` overflow).
[[nodiscard]] std::size_t SampleSize(const EventConfig& event) noexcept;

/// \brief Create the mw::com backed binding behind the client interface.
/// \details Consumes SomeipdService and reports it through IsConnected(). Service discovery for
///          SomeipdService is started during construction, so IsConnected() may still be false
///          when this function returns and becomes true asynchronously.
///
///          Every bridged service in `services` is set up eagerly: a `Role::kProvider` entry
///          creates the `GenericSkeleton` and the SOCom client connector, and a `Role::kConsumer`
///          entry creates the SOCom server connector and starts service discovery. Their
///          availability is independent of IsConnected() and is signalled through the normal SOCom
///          service state. Services that are not in the mw::com configuration are added to it
///          first.
///
///          IsConnected() is true once the peer has accepted `gateway_config` and the event sizes.
/// \param runtime SOCom runtime used to create the connectors.
/// \param someipd_service_specifier mw::com InstanceSpecifier of the SomeipdService instance that
///        the peer provides. Must be unique per someipd on a host, and must be the same value that
///        the peer passes to CreateServer().
/// \param services Bridged service instances, fixed for the process lifetime.
/// \param identifier Optional string used for logging only.
/// \param gateway_config Sent to the peer with AddServiceConfiguration. The binding does not read
///        it.
/// \return Nullptr if `someipd_service_specifier` is invalid or undeployed, if service discovery
///         for SomeipdService could not be started, if any configured service fails validation,
///         deployment, setup, or discovery start, or if `gateway_config` (> 64 KiB) or consumer
///         event sizes (> 1024 events) exceed AddServiceConfiguration capacity.
[[nodiscard]] std::unique_ptr<GatewayIpcBindingClient> CreateClient(
    score::socom::Runtime& runtime,
    const std::string& someipd_service_specifier,
    const ServiceConfigs& services = {},
    std::string_view identifier = {},
    score::cpp::span<const std::byte> gateway_config = {}) noexcept;

/// \brief Create the mw::com backed server binding.
/// \details Provides SomeipdService from GatewayIpcBindingServer::Start() on. Each gatewayd sends
///          its `gateway_config` and consumer event sizes with AddServiceConfiguration, and
///          `handler` sets up the bridged services via `add_bridged_services`. Accepted services
///          stay until the server is destroyed. Consumer service discovery starts on a worker
///          thread after the call is accepted; if that fails, it is logged and the service stays
///          unavailable. Undeployed services are added to the mw::com configuration first.
/// \param runtime SOCom runtime used to create the connectors.
/// \param someipd_service_specifier mw::com InstanceSpecifier of the SomeipdService instance to
///        provide, see CreateClient().
/// \param handler MUST NOT be empty.
/// \return Nullptr if `someipd_service_specifier` is empty or `handler` is empty. Errors creating
///         or offering the SomeipdService skeleton (e.g., invalid or undeployed
///         `someipd_service_specifier`) are reported by `Start()`; calling `Start()` again after
///         it has succeeded returns `MwComBindingError::kLogicErrorAlreadyStarted`.
[[nodiscard]] std::unique_ptr<GatewayIpcBindingServer> CreateServer(score::socom::Runtime& runtime,
                                                                    std::string someipd_service_specifier,
                                                                    GatewayConfigHandler handler) noexcept;

}  // namespace score::gateway_ipc_binding::mw_com

#endif  // SCORE_GATEWAY_IPC_BINDING_GATEWAY_IPC_BINDING_MW_COM_H
