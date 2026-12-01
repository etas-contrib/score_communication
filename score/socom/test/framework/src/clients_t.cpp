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
#include "score/socom/clients_t.h"

#include "score/socom/client_connector.h"
#include "score/socom/event.h"
#include "score/socom/method.h"
#include "score/socom/utilities.h"
#include "score/socom/vector_payload.h"

#include <gmock/gmock.h>

#include <atomic>
#include <cstddef>
#include <future>
#include <memory>
#include <optional>
#include <type_traits>
#include <utility>

namespace score::socom
{
namespace
{

using ::testing::_;
using ::testing::AnyNumber;
using ::testing::Assign;
using ::testing::ByMove;
using ::testing::DoAll;
using ::testing::Return;
using ::testing::Truly;

void MaybeConnect(ClientConnectorCallbacksMock& callbacks,
                  const ClientData::NoConnectHelper& connect_helper,
                  ServiceStateChangeCallback state_change_callback)
{
    if ((ClientData::NoConnectHelper::kMightConnect == connect_helper) && !state_change_callback.empty())
    {
        auto callback = std::make_shared<ServiceStateChangeCallback>(std::move(state_change_callback));
        EXPECT_CALL(callbacks, OnServiceStateChange(_, _, _))
            .Times(AnyNumber())
            .WillRepeatedly([callback](const auto& connector, auto state, const auto& conf) {
                (*callback)(connector, state, conf);
            });
    }
}

ClientConnector::Uptr CreateAndMaybeConnect(ClientConnectorCallbacksMock& callbacks,
                                            ConnectorFactory& factory,
                                            const ServiceInterfaceDefinition& configuration,
                                            const ServiceInstance& instance,
                                            const ClientData::NoConnectHelper& connect_helper,
                                            ServiceStateChangeCallback state_change_callback)
{
    MaybeConnect(callbacks, connect_helper, std::move(state_change_callback));
    return factory.CreateClientConnector(configuration, instance, callbacks);
}

ClientConnector::Uptr CreateAndMaybeConnect(ClientConnectorCallbacksMock& callbacks,
                                            ConnectorFactory& factory,
                                            const ClientData::NoConnectHelper& connect_helper,
                                            ServiceStateChangeCallback state_change_callback)
{
    MaybeConnect(callbacks, connect_helper, std::move(state_change_callback));
    return factory.CreateClientConnector(callbacks);
}

}  // namespace

static_assert(!std::is_default_constructible<ClientData>::value);

ClientData::ClientData(ConnectorFactory& factory) : connector_{factory.CreateAndConnect(callbacks_)} {}

ClientData::ClientData(ConnectorFactory& factory,
                       const NoConnectHelper& connect_helper,
                       ServiceStateChangeCallback state_change_callback)
    : connector_{CreateAndMaybeConnect(callbacks_, factory, connect_helper, std::move(state_change_callback))}
{
}

ClientData::ClientData(ConnectorFactory& factory,
                       const NoConnectHelper& connect_helper,
                       const ServiceInterfaceDefinition& configuration,
                       const ServiceInstance& instance,
                       ServiceStateChangeCallback state_change_callback)
    : connector_{CreateAndMaybeConnect(callbacks_,
                                       factory,
                                       configuration,
                                       instance,
                                       connect_helper,
                                       std::move(state_change_callback))}
{
}

ClientData::ClientData(ConnectorFactory& factory,
                       const ServiceInterfaceDefinition& configuration,
                       const ServiceInstance& instance)
    : connector_{factory.CreateAndConnect(configuration, instance, callbacks_)}
{
}

ClientData::~ClientData()
{
    WaitForAtomics(event_callback_called_,
                   event_request_callback_called_,
                   method_callback_called_,
                   available_,
                   not_available_,
                   event_subscription_status_change_called_,
                   event_payload_allocate_called_);
}

void ClientData::SubscribeEvent(const EventId& event_id, const EventMode mode)
{
    EXPECT_TRUE(connector_->SubscribeEvent(event_id, mode));
}

void ClientData::UnsubscribeEvent(const EventId& event_id)
{
    EXPECT_TRUE(connector_->UnsubscribeEvent(event_id));
}

std::unique_ptr<TemporaryEventSubscription> ClientData::CreateEventSubscription(const EventId& event_id)
{
    return std::make_unique<TemporaryEventSubscription>(*connector_, event_id);
}

std::unique_ptr<TemporaryEventSubscription> ClientData::CreateEventSubscription(
    ServerData& server,
    const EventId& event_id,
    const TemporaryEventSubscription::Brokenness& brokenness)
{
    return std::make_unique<TemporaryEventSubscription>(*connector_, server.GetCallbacks(), event_id, brokenness);
}

void ClientData::RequestEventUpdate(const EventId& event_id) const
{
    EXPECT_TRUE(connector_->RequestEventUpdate(event_id));
}

bool ClientData::IsServiceAvailable() const noexcept
{
    return connector_->IsServiceAvailable();
}

score::Result<WritablePayload> ClientData::AllocateMethodCallPayload(MethodId method_id)
{
    return connector_->AllocateMethodCallPayload(method_id);
}

void ClientData::CallMethod(const MethodId& method_id, const Payload& payload)
{
    auto result = connector_->CallMethod(
        method_id, ClonePayload(payload), MethodCallReplyData{method_callback_.AsFunction(), std::nullopt});
    ASSERT_TRUE(result);
    method_invocations_.emplace_back(std::move(result).value());
}

void ClientData::CallMethod(const MethodId& method_id, const Payload& payload, MethodReplyCallback reply)
{
    CallMethod(method_id, payload, MethodCallReplyData{std::move(reply), std::nullopt});
}

void ClientData::CallMethod(const MethodId& method_id, const Payload& payload, MethodCallReplyData reply)
{
    auto result = connector_->CallMethod(method_id, ClonePayload(payload), std::move(reply));
    ASSERT_TRUE(result);
    method_invocations_.emplace_back(std::move(result).value());
}

void ClientData::CallMethodFireAndForget(const MethodId& method_id, const Payload& payload)
{
    EXPECT_TRUE(method_callback_called_);
    method_invocations_.clear();
    auto result = connector_->CallMethod(method_id, ClonePayload(payload), std::nullopt);
    ASSERT_TRUE(result);
    method_invocations_.emplace_back(std::move(result).value());
}

score::Result<MethodInvocation::Uptr> ClientData::CallMethodFireAndForgetAndReturnInvocation(const MethodId& method_id,
                                                                                             const Payload& payload)
{
    return connector_->CallMethod(method_id, ClonePayload(payload), std::nullopt);
}

const std::atomic<bool>& ClientData::ExpectServiceStateChange(const ServiceState& state)
{
    return ExpectServiceStateChange(1U, state);
}

std::atomic<bool>& ClientData::GetAtomic(const ServiceState& state)
{
    auto& atomi = (ServiceState::kAvailable == state) ? available_ : not_available_;
    return atomi;
}

const std::atomic<bool>& ClientData::ExpectServiceStateChange(const std::size_t count, const ServiceState& state)
{
    const OptionalReference<const ServerServiceInterfaceDefinition> conf;
    return ExpectServiceStateChange(count, state, conf);
}

const std::atomic<bool>& ClientData::ExpectServiceStateChange(
    const std::size_t count,
    const ServiceState& state,
    const OptionalReference<const ServerServiceInterfaceDefinition>& conf)
{
    auto& atomi = GetAtomic(state);
    EXPECT_TRUE(atomi);
    atomi = false;
    if (conf)
    {
        EXPECT_CALL(callbacks_, OnServiceStateChange(_, state, *conf))
            .Times(static_cast<int>(count))
            .WillRepeatedly(Assign(&atomi, true));
    }
    else
    {
        EXPECT_CALL(callbacks_, OnServiceStateChange(_, state, _))
            .Times(static_cast<int>(count))
            .WillRepeatedly(Assign(&atomi, true));
    }
    return atomi;
}

const std::atomic<bool>& ClientData::ExpectEventPayloadAllocation(const EventId& event_id,
                                                                  score::Result<WritablePayload> result)
{
    EXPECT_TRUE(event_payload_allocate_called_);
    event_payload_allocate_called_ = false;
    EXPECT_CALL(callbacks_, OnEventPayloadAllocate(_, event_id))
        .WillOnce(DoAll(Assign(&event_payload_allocate_called_, true), Return(ByMove(std::move(result)))));

    return event_payload_allocate_called_;
}

const std::atomic<bool>& ClientData::ExpectEventUpdate(const EventId& event_id, const Payload& payload)
{
    return ExpectEventUpdates(1U, event_id, payload);
}

const std::atomic<bool>& ClientData::ExpectEventUpdates(const std::size_t& count,
                                                        const EventId& event_id,
                                                        const Payload& payload)
{
    const auto check_update_count = [this, count](
                                        const auto& /*cc*/, auto /*cb_event_id*/, const auto& /*cb_payload*/) {
        num_event_callback_called_++;
        if (count == static_cast<std::size_t>(num_event_callback_called_.load()))
        {
            event_callback_called_ = true;
        }
    };

    EXPECT_TRUE(event_callback_called_);
    event_callback_called_ = false;
    num_event_callback_called_ = 0U;
    EXPECT_CALL(callbacks_, OnEventUpdate(_, event_id, PayloadEq(payload)))
        .Times(static_cast<int>(count))
        .WillRepeatedly(check_update_count);
    return event_callback_called_;
}

std::future<void> ClientData::ExpectEventUpdatesMinNumber(const std::size_t& count,
                                                          const EventId& event_id,
                                                          const Payload& payload)
{
    std::promise<void> event_received;
    auto future = event_received.get_future();

    const auto check_update_count =
        CreateCheckUpdateCount(num_event_callback_called_, count, std::move(event_received));

    EXPECT_CALL(callbacks_, OnEventUpdate(_, event_id, PayloadEq(payload))).WillRepeatedly(check_update_count);
    return future;
}

const std::atomic<bool>& ClientData::ExpectRequestedEventUpdate(const EventId& event_id, const Payload& payload)
{
    EXPECT_TRUE(event_request_callback_called_);
    event_request_callback_called_ = false;
    EXPECT_CALL(callbacks_, OnRequestedEventUpdate(_, event_id, PayloadEq(payload)))
        .WillOnce(Assign(&event_request_callback_called_, true));
    return event_request_callback_called_;
}

std::future<void> ClientData::ExpectRequestedEventUpdatesMinNumber(const std::size_t& count,
                                                                   const EventId& event_id,
                                                                   const Payload& payload)
{
    std::promise<void> event_received;
    auto future = event_received.get_future();

    const auto check_update_count =
        CreateCheckUpdateCount(num_event_callback_called_, count, std::move(event_received));

    EXPECT_CALL(callbacks_, OnRequestedEventUpdate(_, event_id, PayloadEq(payload))).WillRepeatedly(check_update_count);
    return future;
}

const std::atomic<bool>& ClientData::ExpectAndRequestEventUpdate(const EventId& event_id, const Payload& payload)
{
    const auto& cb_called = ExpectRequestedEventUpdate(event_id, payload);
    RequestEventUpdate(event_id);
    return cb_called;
}

const std::atomic<bool>& ClientData::ExpectAndCallMethod(const MethodId& method_id,
                                                         const Payload& payload,
                                                         const MethodResult& method_result)
{
    return ExpectAndCallMethods(1U, method_id, payload, method_result);
}

const std::atomic<bool>& ClientData::ExpectAndCallMethods(const std::size_t& count,
                                                          const MethodId& method_id,
                                                          const Payload& payload,
                                                          const MethodResult& method_result)
{
    const auto check_update_count = [this, count](const auto& /*cb_method_result*/) {
        num_method_callback_called_++;
        if (count == static_cast<std::size_t>(num_method_callback_called_.load()))
        {
            method_callback_called_ = true;
        }
    };

    EXPECT_TRUE(method_callback_called_);
    method_invocations_.clear();
    method_callback_called_ = false;
    num_method_callback_called_ = 0U;
    EXPECT_CALL(method_callback_, Call(Truly([&method_result](const auto& result) {
                    return result == method_result;
                })))
        .Times(static_cast<int>(count))
        .WillRepeatedly(check_update_count);
    for (std::size_t i{0U}; i < count; ++i)
    {
        CallMethod(method_id, payload);
    }
    return method_callback_called_;
}

ClientData::Vector ClientData::CreateClients(ConnectorFactory& factory, const std::size_t& size)
{
    return CreateClients(factory, size, factory.GetConfiguration(), factory.GetInstance());
}

ClientData::Vector ClientData::CreateClients(ConnectorFactory& factory,
                                             const std::size_t& size,
                                             const NoConnectHelper& no_connect)
{
    auto result = ClientData::Vector{size};
    for (auto& item : result)
    {
        item = std::make_unique<ClientData>(factory, no_connect);
    }
    return result;
}

ClientData::Vector ClientData::CreateClients(ConnectorFactory& factory,
                                             const std::size_t& size,
                                             const ServiceInterfaceDefinition& configuration,
                                             const ServiceInstance& instance)
{
    auto result = ClientData::Vector{size};
    for (auto& item : result)
    {
        item = std::make_unique<ClientData>(factory, configuration, instance);
    }
    return result;
}

CallbacksCalled ClientData::ExpectEventUpdate(Vector& clients, const EventId event_id, const Payload& payload)
{
    auto cb = CallbacksCalled{};
    for (auto& cc_cb : clients)
    {
        if (nullptr == cc_cb)
        {
            break;
        }
        const auto& cb_call = cc_cb->ExpectEventUpdate(event_id, payload);
        cb.emplace_back(cb_call);
    }
    return cb;
}

CallbacksCalled ClientData::ExpectAndRequestEventUpdate(Vector& clients, const EventId event_id, const Payload& payload)
{
    auto cb_called = CallbacksCalled{};
    for (auto& client : clients)
    {
        if (nullptr == client)
        {
            break;
        }
        const auto& cb_call = client->ExpectAndRequestEventUpdate(event_id, payload);
        cb_called.emplace_back(cb_call);
    }
    return cb_called;
}

CallbacksCalled ClientData::ExpectAndCallMethod(Vector& clients,
                                                const MethodId method_id,
                                                const Payload& payload,
                                                const MethodResult& method_result)
{
    auto cb_called = CallbacksCalled{};
    for (auto& client : clients)
    {
        if (nullptr == client)
        {
            break;
        }
        const auto& cb_call = client->ExpectAndCallMethod(method_id, payload, method_result);
        cb_called.emplace_back(cb_call);
    }
    return cb_called;
}

Subscriptions ClientData::Subscribe(const ClientData::Vector& clients, const EventId& event_id)
{
    auto result = Subscriptions{};
    result.reserve(clients.size());
    for (const auto& item : clients)
    {
        result.emplace_back(item->CreateEventSubscription(event_id));
    }
    return result;
}

}  // namespace score::socom
