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
#ifndef SCORE_SOCOM_TEST_FRAMEWORK_SERVER_T_H
#define SCORE_SOCOM_TEST_FRAMEWORK_SERVER_T_H

#include "score/socom/connector_factory.h"
#include "score/socom/event.h"
#include "score/socom/method.h"
#include "score/socom/payload.h"
#include "score/socom/server_connector.h"
#include "score/socom/socom_mocks.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <future>

namespace score::socom
{

class ServerData
{
  public:
    explicit ServerData(ConnectorFactory& factory);

    ServerData(ConnectorFactory& factory, MethodId method_id, const Payload& expected_payload);

    ServerData(ConnectorFactory& factory,
               const ServerServiceInterfaceDefinition& configuration,
               const ServiceInstance& instance);

    ServerData(const ServerData&) = delete;
    ServerData(ServerData&&) = delete;

    ~ServerData();

    ServerData& operator=(const ServerData&) = delete;
    ServerData& operator=(ServerData&&) = delete;

    ServerConnectorCallbacksMock& GetCallbacks();

    EnabledServerConnector& GetConnector();

    DisabledServerConnector::Uptr Disable();

    void Enable(DisabledServerConnector::Uptr disabled_connector);

    void UpdateEvent(const EventId& event_id, const Payload& payload);

    void UpdateRequestedEvent(const EventId& event_id, const Payload& payload);

    const std::atomic<bool>& ExpectOnEventSubscriptionChange(
        const EventId& event_id,
        const EventState& state,
        EventSubscriptionChangeCallback subscription_change_callback = {});

    void ExpectEventSubscription(const EventId& event_id);

    void ExpectOnEventSubscriptionChangeNosync(const EventId& event_id, const EventState& state);

    const std::atomic<bool>& ExpectUpdateEventRequest(const EventId& event_id);

    const std::atomic<bool>& ExpectUpdateEventRequests(const EventId& event_id);

    void ExpectAndRespondUpdateEventRequest(const EventId& event_id, const Payload& payload);

    const std::atomic<bool>& ExpectMethodAllocatePayload(const MethodId& method_id,
                                                         score::Result<WritablePayload> result);

    const std::atomic<bool>& ExpectAndRespondMethodCalls(std::size_t counter,
                                                         const MethodId& method_id,
                                                         const Payload& payload,
                                                         const MethodResult& result);

    const std::atomic<bool>& ExpectAndRespondMethodCall(const MethodId& method_id,
                                                        const Payload& payload,
                                                        const MethodResult& result);

    std::future<MethodCallReplyDataOpt> ExpectAndReturnMethodCall(const MethodId& method_id, const Payload& payload);

    std::future<void> ExpectMethodCalls(const std::size_t& min_num, const MethodId& method_id, const Payload& payload);

    [[nodiscard]] EventMode GetEventMode(EventId server_id) const;

  private:
    std::atomic<bool> callback_called_{true};
    std::atomic<bool> method_callback_called_{true};
    std::atomic<bool> subscribed_{true};
    std::atomic<bool> unsubscribed_{true};
    std::atomic<bool> method_payload_allocate_called_{true};
    std::atomic<std::uint32_t> num_method_calls_{0U};
    ServerConnectorCallbacksMock callbacks_;
    EnabledServerConnector::Uptr connector_;
};

}  // namespace score::socom

#endif  // SCORE_SOCOM_TEST_FRAMEWORK_SERVER_T_H
