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
#include "score/socom/impl/server_connector_impl.h"

#include "score/socom/event.h"
#include "score/socom/impl/messages.h"
#include "score/socom/impl/runtime_impl.h"
#include "score/socom/impl/temporary_thread_id_add.h"
#include "score/socom/server_connector.h"
#include "score/socom/service_interface_definition.h"
#include "score/socom/service_interface_identifier.h"

#include <score/assert.hpp>

#include <cstddef>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <tuple>
#include <utility>

namespace score::socom
{

namespace server_connector
{

ClientConnection::ClientConnection(Impl& impl, ClientConnectorEndpoint client) : impl_{impl}, client_{std::move(client)}
{
}

Impl::Impl(RuntimeImpl& runtime,
           ServerServiceInterfaceDefinition configuration,
           ServiceInstance instance,
           DisabledServerConnector::Callbacks callbacks,
           FinalAction final_action)
    : runtime_{runtime},
      configuration_{std::move(configuration)},
      instance_{instance},
      callbacks_{std::move(callbacks)},
      subscriber_(configuration_.GetNumEvents()),
      update_requester_(configuration_.GetNumEvents()),
      event_infos_(configuration_.GetNumEvents()),
      final_action_{std::move(final_action)}
{
    SCORE_LANGUAGE_FUTURECPP_ASSERT(subscriber_.size() == configuration_.GetNumEvents());
    SCORE_LANGUAGE_FUTURECPP_ASSERT(update_requester_.size() == configuration_.GetNumEvents());
    SCORE_LANGUAGE_FUTURECPP_ASSERT(event_infos_.size() == configuration_.GetNumEvents());
}

Impl::~Impl() noexcept
{
    Disable();
}

Impl* Impl::Enable()
{
    if (registration_ != nullptr)
    {
        return nullptr;
    }

    stop_complete_promise_ = {};
    all_clients_disconnected_promise_ = {};
    stop_block_token_ = std::make_shared<FinalAction>([this]() {
        stop_complete_promise_.set_value();
    });
    all_clients_disconnected_block_token_ = std::make_shared<FinalAction>([this]() {
        all_clients_disconnected_promise_.set_value();
    });
    registration_ =
        runtime_.RegisterConnector(configuration_.GetInterface(), instance_, ListenEndpoint{*this, stop_block_token_});

    SCORE_LANGUAGE_FUTURECPP_ASSERT(registration_ != nullptr);

    return this;
}

Impl* Impl::Disable() noexcept
{
    if (registration_ != nullptr)
    {
        registration_.reset();
        {
            const std::lock_guard<std::mutex> lock{mutex_};
            stop_block_token_.reset();
            all_clients_disconnected_block_token_.reset();
            UnsubscribeEvent();
        }
#ifdef WITH_SOCOM_DEADLOCK_DETECTION
        const auto log_on_deadlock = [this]() {
            std::cerr << "SOCom error: A callback causes the EnabledServerConnector instance to "
                         "be destroyed by which the callback is called. This leads to a deadlock "
                         "because the destructor waits until all callbacks are done.: interface="
                      << configuration_.GetInterface().id << "instance=" << instance_.id << std::endl;
        };

        deadlock_detector_.CheckDeadlock(log_on_deadlock);
#endif

        stop_complete_promise_.get_future().wait();
        SendAll(message::ServiceStateChange{ServiceState::kNotAvailable, configuration_});
        all_clients_disconnected_promise_.get_future().wait();
    }
    SCORE_LANGUAGE_FUTURECPP_ASSERT(registration_ == nullptr);
    return this;
}

Result<WritablePayload> Impl::AllocateEventPayload(EventId event_id) noexcept
{
    if (event_id >= configuration_.GetNumEvents())
    {
        return MakeUnexpected(ServerConnectorError::kLogicErrorIdOutOfRange);
    }

    SCORE_LANGUAGE_FUTURECPP_ASSERT(event_id < subscriber_.size());

    std::unique_lock<std::mutex> lock{mutex_};
    const auto clients = subscriber_[event_id].GetClient();
    lock.unlock();

    return Send(clients,
                message::AllocateEventPayload{event_id},
                MakeUnexpected(ServerConnectorError::kRuntimeErrorNoClientSubscribedForEvent));
}

const ServerServiceInterfaceDefinition& Impl::GetConfiguration() const noexcept
{
    return configuration_;
}

const ServiceInstance& Impl::GetServiceInstance() const noexcept
{
    return instance_;
}

Result<void> Impl::UpdateEvent(EventId server_id, Payload payload) noexcept
{
    if (server_id >= configuration_.GetNumEvents())
    {
        return MakeUnexpected(ServerConnectorError::kLogicErrorIdOutOfRange);
    }

    SCORE_LANGUAGE_FUTURECPP_ASSERT(server_id < subscriber_.size());

    std::unique_lock<std::mutex> lock{mutex_};
    const auto clients = subscriber_[server_id].GetClient();
    lock.unlock();

    Send(clients, message::UpdateEvent{server_id, std::move(payload)});
    return Result<void>{};
}

Result<void> Impl::UpdateRequestedEvent(EventId server_id, Payload payload) noexcept
{
    if (server_id >= configuration_.GetNumEvents())
    {
        return MakeUnexpected(ServerConnectorError::kLogicErrorIdOutOfRange);
    }

    SCORE_LANGUAGE_FUTURECPP_ASSERT(server_id < update_requester_.size());

    std::unique_lock<std::mutex> lock{mutex_};
    const auto clients = update_requester_[server_id].GetClient();
    update_requester_[server_id].Clear();
    lock.unlock();

    Send(clients, message::UpdateRequestedEvent{server_id, std::move(payload)});
    return Result<void>{};
}

Result<EventMode> Impl::GetEventMode(EventId server_id) const noexcept
{
    if (server_id >= configuration_.GetNumEvents())
    {
        return MakeUnexpected(ServerConnectorError::kLogicErrorIdOutOfRange);
    }

    SCORE_LANGUAGE_FUTURECPP_ASSERT(server_id < event_infos_.size());

    const std::lock_guard<std::mutex> lock{mutex_};
    return event_infos_[server_id].mode;
}

void Impl::UnsubscribeEvent()
{
    for (std::size_t id = 0U; id < configuration_.GetNumEvents(); ++id)
    {
        subscriber_[id].Clear();
        update_requester_[id].Clear();
    }
}

void Impl::UnsubscribeEvent(const ClientConnection& client)
{
    for (std::size_t id = 0U; id < configuration_.GetNumEvents(); ++id)
    {
        UnsubscribeEvent(client, static_cast<EventId>(id));
    }
}

void Impl::UnsubscribeEvent([[maybe_unused]] const ClientConnection& client, EventId id)
{
    SCORE_LANGUAGE_FUTURECPP_ASSERT(id < subscriber_.size());
    SCORE_LANGUAGE_FUTURECPP_ASSERT(id < update_requester_.size());
    SCORE_LANGUAGE_FUTURECPP_ASSERT(id < event_infos_.size());

    std::unique_lock<std::mutex> lock{mutex_};
    const auto was_subscribed = subscriber_[id].Clear();
    std::ignore = update_requester_[id].Clear();
    lock.unlock();

    if (was_subscribed)
    {
#ifdef WITH_SOCOM_DEADLOCK_DETECTION
        const TemporaryThreadIdAdd tmptia{deadlock_detector_.EnterCallback()};
#endif
        callbacks_.on_event_subscription_change(*this, id, EventState::kUnsubscribed);
    }
}

void Impl::RemoveClient()
{
    UnsubscribeEvent(*client_);
    std::optional<ClientConnection> removed_client{};
    {
        const std::lock_guard<std::mutex> lock{mutex_};
        if (client_.has_value())
        {
            removed_client.emplace(std::move(*client_));
            client_.reset();
        }
    }
    // Destroy removed_client outside mutex_ so the client stop token FinalAction runs unlocked.
}

message::Connect::ReturnType Impl::Receive(message::Connect message)
{
    std::unique_lock<std::mutex> lock{mutex_};
    if (nullptr == stop_block_token_)
    {
        return MakeUnexpected(Error::kRuntimeErrorServiceNotAvailable);
    }

    SCORE_LANGUAGE_FUTURECPP_ASSERT(!client_.has_value());

    client_.emplace(*this, message.endpoint);
    auto stop_block_token_copy = all_clients_disconnected_block_token_;
    lock.unlock();

    auto reference_token =
        std::make_shared<FinalAction>([this, stop_block_token_copy = std::move(stop_block_token_copy)]() {
            this->RemoveClient();
        });

    return message::Connect::ReturnType{{ServerConnectorEndpoint{*client_, std::move(reference_token)},
                                         message::ServiceStateChange{ServiceState::kAvailable, configuration_}}};
}

message::CallMethod::ReturnType Impl::Receive([[maybe_unused]] const ClientConnection& client,
                                              message::CallMethod message)
{
    if (message.id >= configuration_.GetNumMethods())
    {
        return MakeUnexpected(Error::kLogicErrorIdOutOfRange);
    }

    SCORE_LANGUAGE_FUTURECPP_ASSERT(message.id < configuration_.GetNumMethods());

#ifdef WITH_SOCOM_DEADLOCK_DETECTION
    const TemporaryThreadIdAdd tmptia{deadlock_detector_.EnterCallback()};
#endif
    return {callbacks_.on_method_call(*this, message.id, std::move(message.payload), std::move(message.reply_data))};
}

message::AllocateMethodCallPayload::ReturnType Impl::Receive([[maybe_unused]] const ClientConnection& client,
                                                             message::AllocateMethodCallPayload message)
{
    if (message.id >= configuration_.GetNumMethods())
    {
        return MakeUnexpected(Error::kLogicErrorIdOutOfRange);
    }

    SCORE_LANGUAGE_FUTURECPP_ASSERT(message.id < configuration_.GetNumMethods());

#ifdef WITH_SOCOM_DEADLOCK_DETECTION
    const TemporaryThreadIdAdd tmptia{deadlock_detector_.EnterCallback()};
#endif
    return callbacks_.on_method_call_payload_allocate(*this, message.id);
}

message::SubscribeEvent::ReturnType Impl::Receive(const ClientConnection& client, message::SubscribeEvent message)
{
    if (message.id >= event_infos_.size())
    {
        return MakeUnexpected(Error::kLogicErrorIdOutOfRange);
    }

    SCORE_LANGUAGE_FUTURECPP_ASSERT(message.id < event_infos_.size());
    SCORE_LANGUAGE_FUTURECPP_ASSERT(message.id < subscriber_.size());
    SCORE_LANGUAGE_FUTURECPP_ASSERT(message.id < update_requester_.size());

    std::unique_lock<std::mutex> lock{mutex_};

    const auto already_subscribed = subscriber_[message.id].GetClient().has_value();
    const auto already_update_requester = update_requester_[message.id].GetClient().has_value();
    subscriber_[message.id].SetClient(client);
    const auto is_update_requester = (message.mode == EventMode::kUpdateAndInitialValue);

    if (is_update_requester)
    {
        update_requester_[message.id].SetClient(client);
        event_infos_[message.id].mode = EventMode::kUpdateAndInitialValue;
    }

    lock.unlock();

    if (!already_subscribed)
    {
#ifdef WITH_SOCOM_DEADLOCK_DETECTION
        const TemporaryThreadIdAdd tmptia{deadlock_detector_.EnterCallback()};
#endif
        callbacks_.on_event_subscription_change(*this, message.id, EventState::kSubscribed);
    }

    if (is_update_requester && !already_update_requester)
    {
#ifdef WITH_SOCOM_DEADLOCK_DETECTION
        const TemporaryThreadIdAdd tmptia{deadlock_detector_.EnterCallback()};
#endif
        callbacks_.on_event_update_request(*this, message.id);
    }

    return message::SubscribeEvent::ReturnType{};
}

message::UnsubscribeEvent::ReturnType Impl::Receive(const ClientConnection& client, message::UnsubscribeEvent message)
{
    if (message.id >= event_infos_.size())
    {
        return MakeUnexpected(Error::kLogicErrorIdOutOfRange);
    }

    UnsubscribeEvent(client, message.id);
    return message::UnsubscribeEvent::ReturnType{};
}

message::RequestEventUpdate::ReturnType Impl::Receive(const ClientConnection& client,
                                                      message::RequestEventUpdate message)
{
    if (message.id >= update_requester_.size())
    {
        return MakeUnexpected(Error::kLogicErrorIdOutOfRange);
    }

    SCORE_LANGUAGE_FUTURECPP_ASSERT(message.id < update_requester_.size());

    std::unique_lock<std::mutex> lock{mutex_};

    const auto already_update_requester = update_requester_[message.id].GetClient().has_value();
    if (already_update_requester)
    {
        return message::RequestEventUpdate::ReturnType{};
    }

    update_requester_[message.id].SetClient(client);
    lock.unlock();

    {
#ifdef WITH_SOCOM_DEADLOCK_DETECTION
        const TemporaryThreadIdAdd tmptia{deadlock_detector_.EnterCallback()};
#endif
        callbacks_.on_event_update_request(*this, message.id);
    }
    return message::RequestEventUpdate::ReturnType{};
}

}  // namespace server_connector

std::unique_ptr<EnabledServerConnector> DisabledServerConnector::Enable(
    std::unique_ptr<DisabledServerConnector> connector)
{
    auto* const enabled_server_connector = connector->Enable();
    SCORE_LANGUAGE_FUTURECPP_ASSERT(enabled_server_connector != nullptr);
    std::ignore = connector.release();
    return std::unique_ptr<EnabledServerConnector>{enabled_server_connector};
}

std::unique_ptr<DisabledServerConnector> EnabledServerConnector::Disable(
    std::unique_ptr<EnabledServerConnector> connector) noexcept
{
    auto* const disabled_server_connector = connector->Disable();
    SCORE_LANGUAGE_FUTURECPP_ASSERT(disabled_server_connector != nullptr);
    std::ignore = connector.release();
    return std::unique_ptr<DisabledServerConnector>{disabled_server_connector};
}

}  // namespace score::socom
