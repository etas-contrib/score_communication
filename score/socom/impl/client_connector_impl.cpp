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
#include "score/socom/impl/client_connector_impl.h"

#include "score/socom/client_connector.h"
#include "score/socom/event.h"
#include "score/socom/final_action.h"
#include "score/socom/impl/messages.h"
#include "score/socom/impl/server_connector_impl.h"

#include <score/assert.hpp>

#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>

namespace score::socom::client_connector
{

Impl::Impl(ServiceInterfaceDefinition configuration, ServiceInstance instance, ClientConnector::Callbacks callbacks)
    : configuration_{std::move(configuration)},
      instance_{instance},
      callbacks_{std::move(callbacks)},
      stop_block_token_{std::make_shared<FinalAction>([this]() {
          stop_complete_promise_.set_value();
      })}
{
}

Impl::~Impl() noexcept
{
    {
        ReferenceToken stop_block_token_to_reset{};
        std::optional<ServerConnectorEndpoint> server_to_reset{};
        {
            const std::lock_guard<std::mutex> lock{mutex_};
            stop_block_token_to_reset.swap(stop_block_token_);
            server_to_reset.swap(server_);
        }
        // Reset outside mutex_ because dropping server_ synchronously triggers RemoveClient() and
        // server-side on_event_subscription_change callbacks.
        stop_block_token_to_reset.reset();
        server_to_reset.reset();
        // Resetting registration may invoke callbacks; actions from an active registration
        // are already blocked because stop_block_token_ has been reset.
        registration_.reset();
    }
#ifdef WITH_SOCOM_DEADLOCK_DETECTION
    const auto log_on_deadlock = [this]() {
        std::cerr << "SOCom error: A callback causes the ClientConnector instance to be destroyed "
                     "by which the callback is called. This leads to a deadlock because the "
                     "destructor waits until all callbacks are done.: interface="
                  << configuration_.interface.id << std::endl;
    };

    deadlock_detector_.CheckDeadlock(log_on_deadlock);
#endif
    const auto wait_for_stop_complete = [this]() {
        stop_complete_promise_.get_future().wait();
    };
    const FinalAction catch_promise_exceptions{wait_for_stop_complete};
}

message::SubscribeEvent::ReturnType Impl::SubscribeEvent(EventId client_id, EventMode mode) const noexcept
{
    return Send(message::SubscribeEvent{client_id, mode});
}

message::UnsubscribeEvent::ReturnType Impl::UnsubscribeEvent(EventId client_id) const noexcept
{
    return Send(message::UnsubscribeEvent{client_id});
}

message::RequestEventUpdate::ReturnType Impl::RequestEventUpdate(EventId client_id) const noexcept
{
    return Send(message::RequestEventUpdate{client_id});
}

message::CallMethod::ReturnType Impl::CallMethod(MethodId client_id,
                                                 Payload payload,
                                                 MethodCallReplyDataOpt reply_data) const noexcept
{
    if (reply_data.has_value())
    {
        reply_data->SetBlockToken(CreateWeakBlockToken()
#ifdef WITH_SOCOM_DEADLOCK_DETECTION
                                      ,
                                  deadlock_detector_
#endif
        );
    }

    return Send(message::CallMethod{client_id, std::move(payload), std::move(reply_data)});
}

Result<WritablePayload> Impl::AllocateMethodCallPayload(MethodId method_id) noexcept
{
    return Send(message::AllocateMethodCallPayload{method_id});
}

const ServiceInterfaceDefinition& Impl::GetConfiguration() const noexcept
{
    return configuration_;
}

const ServiceInstance& Impl::GetServiceInstance() const noexcept
{
    return instance_;
}

bool Impl::IsServiceAvailable() const noexcept
{
    const std::lock_guard<std::mutex> lock{mutex_};
    return server_.has_value();
}

message::ServiceStateChange::ReturnType Impl::Receive(message::ServiceStateChange message)
{
    if (message.state == ServiceState::kNotAvailable)
    {
        std::optional<ServerConnectorEndpoint> server_to_reset{};
        {
            const std::lock_guard<std::mutex> lock{mutex_};
            server_to_reset.swap(server_);
        }
        // Destroy server_to_reset outside mutex_ to avoid lock nesting and callbacks under lock.
    }
#ifdef WITH_SOCOM_DEADLOCK_DETECTION
    const TemporaryThreadIdAdd tmptia{deadlock_detector_.EnterCallback()};
#endif
    callbacks_.on_service_state_change(*this, message.state, message.configuration);
}

message::UpdateEvent::ReturnType Impl::Receive(message::UpdateEvent message)
{
#ifdef WITH_SOCOM_DEADLOCK_DETECTION
    const TemporaryThreadIdAdd tmptia{deadlock_detector_.EnterCallback()};
#endif
    callbacks_.on_event_update(*this, message.id, std::move(message.payload));
}

message::UpdateRequestedEvent::ReturnType Impl::Receive(message::UpdateRequestedEvent message)
{
#ifdef WITH_SOCOM_DEADLOCK_DETECTION
    const TemporaryThreadIdAdd tmptia{deadlock_detector_.EnterCallback()};
#endif
    callbacks_.on_event_requested_update(*this, message.id, std::move(message.payload));
}

message::AllocateEventPayload::ReturnType Impl::Receive(message::AllocateEventPayload message)
{
#ifdef WITH_SOCOM_DEADLOCK_DETECTION
    const TemporaryThreadIdAdd tmptia{deadlock_detector_.EnterCallback()};
#endif
    return callbacks_.on_event_payload_allocate(*this, message.id);
}

Impl::ServerIndication Impl::MakeOnServerUpdateCallback()
{
    return [this, weak_stop_token = CreateWeakBlockToken()](const ServerConnectorListenEndpoint& listen_endpoint) {
        auto locked_token = weak_stop_token.lock();
        if (nullptr == locked_token)
        {
            return;
        }

        auto endpoint = ClientConnectorEndpoint(*this, std::move(locked_token));
        const auto connect_return = listen_endpoint.Send(message::Connect{endpoint});
        if (!connect_return)
        {
            return;
        }

        if (SetIdMappingsAndServer(*connect_return))
        {
            Receive(connect_return->service_state);
        }
    };
}

void Impl::SetRegistration(Registration registration)
{
    registration_ = std::move(registration);
    SCORE_LANGUAGE_FUTURECPP_ASSERT(registration_);
}

bool Impl::SetIdMappingsAndServer(const message::ConnectReturn& connect_return)
{
    const std::lock_guard<std::mutex> lock{mutex_};
    if (nullptr == stop_block_token_)
    {
        return false;
    }

    server_ = connect_return.endpoint;
    return true;
}

WeakReferenceToken Impl::CreateWeakBlockToken() const
{
    const std::lock_guard<std::mutex> lock{mutex_};
    return WeakReferenceToken{stop_block_token_};
}

}  // namespace score::socom::client_connector
