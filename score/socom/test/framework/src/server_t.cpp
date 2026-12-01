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
#include "score/socom/server_t.h"

#include "score/socom/method.h"
#include "score/socom/payload.h"
#include "score/socom/server_connector.h"
#include "score/socom/socom_mocks.h"
#include "score/socom/utilities.h"
#include "score/socom/vector_payload.h"

#include <atomic>
#include <future>
#include <memory>
#include <type_traits>
#include <utility>

namespace score::socom
{
namespace
{

using ::testing::_;
using ::testing::Assign;
using ::testing::ByMove;
using ::testing::DoAll;
using ::testing::Return;

ServerConnectorCallbacksMock& ExpectMethodCall(ServerConnectorCallbacksMock& sc_callbacks,
                                               const MethodId& method_id,
                                               const Payload& expected_payload)
{
    EXPECT_CALL(sc_callbacks, OnMethodCall(_, method_id, PayloadEq(expected_payload), _));
    return sc_callbacks;
}

auto IgnoreCall()
{
    return []() {};
}

}  // namespace

static_assert(!std::is_default_constructible<ServerData>::value);

ServerData::ServerData(ConnectorFactory& factory) : connector_{factory.CreateAndEnable(callbacks_)} {}

ServerData::ServerData(ConnectorFactory& factory, MethodId method_id, const Payload& expected_payload)
    : connector_{factory.CreateAndEnable(ExpectMethodCall(callbacks_, method_id, expected_payload))}
{
}

ServerData::ServerData(ConnectorFactory& factory,
                       const ServerServiceInterfaceDefinition& configuration,
                       const ServiceInstance& instance)
    : connector_{factory.CreateAndEnable(configuration, instance, callbacks_)}
{
}

ServerData::~ServerData()
{
    WaitForAtomics(
        callback_called_, method_callback_called_, subscribed_, unsubscribed_, method_payload_allocate_called_);
}

ServerConnectorCallbacksMock& ServerData::GetCallbacks()
{
    return callbacks_;
}

EnabledServerConnector& ServerData::GetConnector()
{
    return *connector_;
}

DisabledServerConnector::Uptr ServerData::Disable()
{
    return EnabledServerConnector::Disable(std::move(connector_));
}

void ServerData::Enable(DisabledServerConnector::Uptr disabled_connector)
{
    connector_ = DisabledServerConnector::Enable(std::move(disabled_connector));
}

void ServerData::UpdateEvent(const EventId& event_id, const Payload& payload)
{
    EXPECT_TRUE(connector_->UpdateEvent(event_id, ClonePayload(payload)));
}

void ServerData::UpdateRequestedEvent(const EventId& event_id, const Payload& payload)
{
    EXPECT_TRUE(connector_->UpdateRequestedEvent(event_id, ClonePayload(payload)));
}

const std::atomic<bool>& ServerData::ExpectOnEventSubscriptionChange(
    const EventId& event_id,
    const EventState& state,
    EventSubscriptionChangeCallback subscription_change_callback)
{
    auto& atomi = (state == EventState::kSubscribed) ? subscribed_ : unsubscribed_;
    EXPECT_TRUE(atomi);
    atomi = false;

    auto callback = std::make_shared<EventSubscriptionChangeCallback>(std::move(subscription_change_callback));
    auto call_callback = [callback](auto& sc, const auto cb_event_id, const auto cb_state) {
        if (!callback->empty())
        {
            (*callback)(sc, cb_event_id, cb_state);
        }
    };

    EXPECT_CALL(callbacks_, OnEventSubscriptionChange(_, event_id, state))
        .WillOnce(DoAll(call_callback, Assign(&atomi, true)));
    return atomi;
}

void ServerData::ExpectOnEventSubscriptionChangeNosync(const EventId& event_id, const EventState& state)
{
    EXPECT_CALL(callbacks_, OnEventSubscriptionChange(_, event_id, state));
}

const std::atomic<bool>& ServerData::ExpectUpdateEventRequest(const EventId& event_id)
{
    EXPECT_TRUE(callback_called_);
    callback_called_ = false;
    EXPECT_CALL(callbacks_, OnEventUpdateRequest(_, event_id)).WillOnce(Assign(&callback_called_, true));
    return callback_called_;
}

const std::atomic<bool>& ServerData::ExpectUpdateEventRequests(const EventId& event_id)
{
    EXPECT_TRUE(callback_called_);
    callback_called_ = false;
    EXPECT_CALL(callbacks_, OnEventUpdateRequest(_, event_id))
        .WillOnce(Assign(&callback_called_, true))
        .WillRepeatedly(IgnoreCall());
    return callback_called_;
}

void ServerData::ExpectAndRespondUpdateEventRequest(const EventId& event_id, const Payload& payload)
{
    auto cloned = std::make_shared<Payload>(ClonePayload(payload));
    EXPECT_CALL(callbacks_, OnEventUpdateRequest(_, event_id))
        .WillOnce([cloned](EnabledServerConnector& connector, const EventId& eid) {
            EXPECT_TRUE(connector.UpdateRequestedEvent(eid, ClonePayload(*cloned)));
        });
}

const std::atomic<bool>& ServerData::ExpectMethodAllocatePayload(const MethodId& method_id,
                                                                 score::Result<WritablePayload> result)
{
    EXPECT_TRUE(method_payload_allocate_called_);
    method_payload_allocate_called_ = false;
    EXPECT_CALL(callbacks_, OnMethodCallPayloadAllocate(_, method_id))
        .WillOnce(DoAll(Assign(&method_payload_allocate_called_, true), Return(ByMove(std::move(result)))));

    return method_payload_allocate_called_;
}

const std::atomic<bool>& ServerData::ExpectAndRespondMethodCalls(const std::size_t counter,
                                                                 const MethodId& method_id,
                                                                 const Payload& payload,
                                                                 const MethodResult& result)
{
    EXPECT_TRUE(method_callback_called_);
    method_callback_called_ = false;
    num_method_calls_ = 0U;

    const auto reply = [this, &result, counter](auto& /*connector*/, auto /*mid*/, const auto& /*pl*/, const auto& cb) {
        if (cb.has_value())
        {
            cb->Reply(result);
        }
        num_method_calls_++;
        if (counter == static_cast<std::size_t>(num_method_calls_.load()))
        {
            method_callback_called_ = true;
        }
        return std::make_unique<MethodInvocation>();
    };

    EXPECT_CALL(callbacks_, OnMethodCall(_, method_id, PayloadEq(payload), _))
        .Times(static_cast<int>(counter))
        .WillRepeatedly(reply);
    return method_callback_called_;
}

const std::atomic<bool>& ServerData::ExpectAndRespondMethodCall(const MethodId& method_id,
                                                                const Payload& payload,
                                                                const MethodResult& result)
{
    return ExpectAndRespondMethodCalls(1U, method_id, payload, result);
}

std::future<MethodCallReplyDataOpt> ServerData::ExpectAndReturnMethodCall(const MethodId& method_id,
                                                                          const Payload& payload)
{
    EXPECT_TRUE(method_callback_called_);
    method_callback_called_ = false;

    auto saved_callback = std::make_shared<std::promise<MethodCallReplyDataOpt>>();

    EXPECT_CALL(callbacks_, OnMethodCall(_, method_id, PayloadEq(payload), _))
        .WillOnce([this, saved_callback](auto& /*connector*/, auto /*mid*/, const auto& /*pl*/, auto cb) {
            method_callback_called_ = true;
            saved_callback->set_value(std::move(cb));
            return std::make_unique<MethodInvocation>();
        });

    return saved_callback->get_future();
}

std::future<void> ServerData::ExpectMethodCalls(const std::size_t& min_num,
                                                const MethodId& method_id,
                                                const Payload& payload)
{
    std::promise<void> methods_called;
    auto methods_called_future = methods_called.get_future();

    auto check_update_count = CreateCheckUpdateCount(num_method_calls_, min_num, std::move(methods_called));

    EXPECT_CALL(callbacks_, OnMethodCall(_, method_id, PayloadEq(payload), _))
        .WillRepeatedly(DoAll(check_update_count, []() {
            return nullptr;
        }));
    return methods_called_future;
}

EventMode ServerData::GetEventMode(EventId server_id) const
{
    auto result = connector_->GetEventMode(server_id);
    EXPECT_TRUE(result);
    return std::move(result).value_or(EventMode::kUpdate);
}

void ServerData::ExpectEventSubscription(const EventId& event_id)
{
    ExpectOnEventSubscriptionChangeNosync(event_id, EventState::kSubscribed);
    ExpectOnEventSubscriptionChangeNosync(event_id, EventState::kUnsubscribed);
}

}  // namespace score::socom
