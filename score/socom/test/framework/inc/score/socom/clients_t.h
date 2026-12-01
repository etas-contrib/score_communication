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
#ifndef SCORE_SOCOM_TEST_FRAMEWORK_CLIENTS_T_H
#define SCORE_SOCOM_TEST_FRAMEWORK_CLIENTS_T_H

#include "score/socom/client_connector.h"
#include "score/socom/connector_factory.h"
#include "score/socom/server_t.h"
#include "score/socom/socom_mocks.h"
#include "score/socom/temporary_event_subscription.h"
#include "score/socom/utilities.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <future>
#include <memory>
#include <vector>

namespace score::socom
{

class ClientData
{
  public:
    using Vector = std::vector<std::unique_ptr<ClientData>>;

    enum class NoConnectHelper
    {
        kNoConnect,
        kMightConnect,
    };

    explicit ClientData(ConnectorFactory& factory);

    ClientData(ConnectorFactory& factory,
               const NoConnectHelper& connect_helper,
               ServiceStateChangeCallback state_change_callback = {});

    ClientData(ConnectorFactory& factory,
               const NoConnectHelper& connect_helper,
               const ServiceInterfaceDefinition& configuration,
               const ServiceInstance& instance,
               ServiceStateChangeCallback state_change_callback = {});

    ClientData(ConnectorFactory& factory,
               const ServiceInterfaceDefinition& configuration,
               const ServiceInstance& instance);

    ClientData(const ClientData&) = delete;
    ClientData(ClientData&&) = delete;

    ~ClientData();

    ClientData& operator=(const ClientData&) = delete;
    ClientData& operator=(ClientData&&) = delete;

    void SubscribeEvent(const EventId& event_id, EventMode mode = EventMode::kUpdate);

    void UnsubscribeEvent(const EventId& event_id);

    std::unique_ptr<TemporaryEventSubscription> CreateEventSubscription(const EventId& event_id);

    std::unique_ptr<TemporaryEventSubscription> CreateEventSubscription(
        ServerData& server,
        const EventId& event_id,
        const TemporaryEventSubscription::Brokenness& brokenness);

    void RequestEventUpdate(const EventId& event_id) const;

    [[nodiscard]] bool IsServiceAvailable() const noexcept;

    score::Result<WritablePayload> AllocateMethodCallPayload(MethodId method_id);

    void CallMethod(const MethodId& method_id, const Payload& payload);

    void CallMethod(const MethodId& method_id, const Payload& payload, MethodReplyCallback reply);

    void CallMethod(const MethodId& method_id, const Payload& payload, MethodCallReplyData reply);

    void CallMethodFireAndForget(const MethodId& method_id, const Payload& payload);

    score::Result<MethodInvocation::Uptr> CallMethodFireAndForgetAndReturnInvocation(const MethodId& method_id,
                                                                                     const Payload& payload);

    const std::atomic<bool>& ExpectServiceStateChange(const ServiceState& state);

    const std::atomic<bool>& ExpectServiceStateChange(std::size_t count, const ServiceState& state);

    const std::atomic<bool>& ExpectServiceStateChange(
        std::size_t count,
        const ServiceState& state,
        const OptionalReference<const ServerServiceInterfaceDefinition>& conf);

    const std::atomic<bool>& ExpectEventPayloadAllocation(const EventId& event_id,
                                                          score::Result<WritablePayload> result);

    const std::atomic<bool>& ExpectEventUpdate(const EventId& event_id, const Payload& payload);

    const std::atomic<bool>& ExpectEventUpdates(const std::size_t& count,
                                                const EventId& event_id,
                                                const Payload& payload);

    std::future<void> ExpectEventUpdatesMinNumber(const std::size_t& count,
                                                  const EventId& event_id,
                                                  const Payload& payload);

    const std::atomic<bool>& ExpectRequestedEventUpdate(const EventId& event_id, const Payload& payload);

    std::future<void> ExpectRequestedEventUpdatesMinNumber(const std::size_t& count,
                                                           const EventId& event_id,
                                                           const Payload& payload);

    const std::atomic<bool>& ExpectAndRequestEventUpdate(const EventId& event_id, const Payload& payload);

    const std::atomic<bool>& ExpectAndCallMethod(const MethodId& method_id,
                                                 const Payload& payload,
                                                 const MethodResult& method_result);

    const std::atomic<bool>& ExpectAndCallMethods(const std::size_t& count,
                                                  const MethodId& method_id,
                                                  const Payload& payload,
                                                  const MethodResult& method_result);

    static Vector CreateClients(ConnectorFactory& factory, const std::size_t& size);

    static Vector CreateClients(ConnectorFactory& factory, const std::size_t& size, const NoConnectHelper& no_connect);

    static Vector CreateClients(ConnectorFactory& factory,
                                const std::size_t& size,
                                const ServiceInterfaceDefinition& configuration,
                                const ServiceInstance& instance);

    static CallbacksCalled ExpectEventUpdate(Vector& clients, EventId event_id, const Payload& payload);

    static CallbacksCalled ExpectAndRequestEventUpdate(Vector& clients, EventId event_id, const Payload& payload);

    static CallbacksCalled ExpectAndCallMethod(Vector& clients,
                                               MethodId method_id,
                                               const Payload& payload,
                                               const MethodResult& method_result);

    static Subscriptions Subscribe(const ClientData::Vector& clients, const EventId& event_id);

  private:
    std::atomic<bool>& GetAtomic(const ServiceState& state);

    std::atomic<bool> event_callback_called_{true};
    std::atomic<bool> event_request_callback_called_{true};
    std::atomic<bool> event_subscription_status_change_called_{true};
    std::atomic<bool> method_callback_called_{true};
    std::atomic<bool> not_available_{true};
    std::atomic<bool> available_{true};
    std::atomic<bool> event_payload_allocate_called_{true};
    std::atomic<std::uint32_t> num_event_callback_called_{0U};
    std::atomic<std::uint32_t> num_method_callback_called_{0U};
    ClientConnectorCallbacksMock callbacks_;
    MethodReplyCallbackMock method_callback_;
    std::vector<MethodInvocation::Uptr> method_invocations_;
    ClientConnector::Uptr connector_;
};

}  // namespace score::socom

#endif  // SCORE_SOCOM_TEST_FRAMEWORK_CLIENTS_T_H
