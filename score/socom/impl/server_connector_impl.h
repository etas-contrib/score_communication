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
#ifndef SCORE_SOCOM_IMPL_SERVER_CONNECTOR_IMPL_H
#define SCORE_SOCOM_IMPL_SERVER_CONNECTOR_IMPL_H

#include "score/socom/final_action.h"
#include "score/socom/impl/endpoint.h"
#include "score/socom/impl/messages.h"
#include "score/socom/impl/runtime_registration.h"
#include "score/socom/impl/temporary_thread_id_add.h"
#include "score/socom/server_connector.h"
#include "score/socom/service_interface_definition.h"
#include "score/socom/service_interface_identifier.h"

#include <future>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

namespace score::socom
{

class RuntimeImpl;

namespace server_connector
{

class Impl;

class ClientConnection
{
  public:
    explicit ClientConnection(Impl& impl, ClientConnectorEndpoint client);

    template <typename MessageType>
    typename MessageType::ReturnType Receive(MessageType message) const;

    [[nodiscard]] ClientConnectorEndpoint GetClientEndpoint() const;

  private:
    Impl& impl_;
    ClientConnectorEndpoint client_;
};

class Event
{
  public:
    void SetClient(const ClientConnection& client)
    {
        client_ = &client;
    }

    bool Clear()
    {
        const auto had_client = (nullptr != client_);
        client_ = nullptr;
        return had_client;
    }

    [[nodiscard]] std::optional<ClientConnectorEndpoint> GetClient() const
    {
        if (nullptr == client_)
        {
            return std::nullopt;
        }
        return client_->GetClientEndpoint();
    }

  private:
    const ClientConnection* client_{nullptr};
};

class Impl final : virtual public DisabledServerConnector, virtual public EnabledServerConnector
{
  public:
    using ListenEndpoint = ServerConnectorListenEndpoint;
    using Endpoint = ServerConnectorEndpoint;

    Impl(RuntimeImpl& runtime,
         ServerServiceInterfaceDefinition configuration,
         ServiceInstance instance,
         DisabledServerConnector::Callbacks callbacks,
         FinalAction final_action);
    Impl(const Impl&) = delete;
    Impl(Impl&&) = delete;
    Impl& operator=(const Impl&) = delete;
    Impl& operator=(Impl&&) = delete;

    ~Impl() noexcept override;

    // EnabledServerConnector / DisabledServerConnector interface
    Result<void> UpdateEvent(EventId server_id, Payload payload) noexcept override;
    Result<void> UpdateRequestedEvent(EventId server_id, Payload payload) noexcept override;
    Result<EventMode> GetEventMode(EventId server_id) const noexcept override;
    Impl* Enable() override;
    Impl* Disable() noexcept override;
    Result<WritablePayload> AllocateEventPayload(EventId event_id) noexcept override;
    const ServerServiceInterfaceDefinition& GetConfiguration() const noexcept override;
    const ServiceInstance& GetServiceInstance() const noexcept override;

    // Endpoint APIs
    message::Connect::ReturnType Receive(message::Connect message);

    message::CallMethod::ReturnType Receive(const ClientConnection& client, message::CallMethod message);
    message::SubscribeEvent::ReturnType Receive(const ClientConnection& client, message::SubscribeEvent message);
    message::UnsubscribeEvent::ReturnType Receive(const ClientConnection& client, message::UnsubscribeEvent message);
    message::RequestEventUpdate::ReturnType Receive(const ClientConnection& client,
                                                    message::RequestEventUpdate message);
    message::AllocateMethodCallPayload::ReturnType Receive(const ClientConnection& client,
                                                           message::AllocateMethodCallPayload message);

  private:
    struct EventInfo
    {
        EventMode mode{EventMode::kUpdate};
    };

    using Events = std::vector<Event>;
    using EventInfos = std::vector<EventInfo>;

    void UnsubscribeEvent();
    void UnsubscribeEvent(const ClientConnection& client);
    void UnsubscribeEvent(const ClientConnection& client, EventId id);
    void RemoveClient();

    template <typename MessageType>
    void SendAll(MessageType message) const;

    template <typename MessageType>
    static void Send(const ClientConnectorEndpoint& client, MessageType message);

    template <typename MessageType>
    static void Send(const std::optional<ClientConnectorEndpoint>& client, MessageType message);

    template <typename MessageType>
    static typename MessageType::ReturnType Send(const std::optional<ClientConnectorEndpoint>& client,
                                                 MessageType message,
                                                 typename MessageType::ReturnType default_return_value = {});

    RuntimeImpl& runtime_;
    const ServerServiceInterfaceDefinition configuration_;
    const ServiceInstance instance_;
    const DisabledServerConnector::Callbacks callbacks_;
#ifdef WITH_SOCOM_DEADLOCK_DETECTION
    DeadlockDetector deadlock_detector_;
#endif
    mutable std::mutex mutex_;
    std::promise<void> stop_complete_promise_;
    std::promise<void> all_clients_disconnected_promise_;
    ReferenceToken stop_block_token_;                      // Protected by mutex_
    ReferenceToken all_clients_disconnected_block_token_;  // Protected by mutex_
    Events subscriber_;                                    // Entries protected by mutex_
    Events update_requester_;                              // Entries protected by mutex_
    EventInfos event_infos_;                               // Entries protected by mutex_
    std::optional<ClientConnection> client_;               // Protected by mutex_
    Registration registration_;
    FinalAction final_action_;
};

template <typename MessageType>
void Impl::SendAll(MessageType message) const
{
    std::unique_lock<std::mutex> lock{mutex_};
    const auto locked_client = client_;
    lock.unlock();

    if (locked_client)
    {
        locked_client->GetClientEndpoint().Send(std::move(message));
    }
}

template <typename MessageType>
void Impl::Send(const ClientConnectorEndpoint& client, MessageType message)
{
    client.Send(std::move(message));
}

template <typename MessageType>
void Impl::Send(const std::optional<ClientConnectorEndpoint>& client, MessageType message)
{
    if (client)
    {
        client->Send(std::move(message));
    }
}

template <typename MessageType>
typename MessageType::ReturnType Impl::Send(const std::optional<ClientConnectorEndpoint>& client,
                                            MessageType message,
                                            typename MessageType::ReturnType default_return_value)
{
    if (client)
    {
        return client->Send(std::move(message));
    }
    return default_return_value;
}

template <typename MessageType>
typename MessageType::ReturnType ClientConnection::Receive(MessageType message) const
{
    return impl_.Receive(*this, std::move(message));
}

inline ClientConnectorEndpoint ClientConnection::GetClientEndpoint() const
{
    return client_;
}

}  // namespace server_connector
}  // namespace score::socom

#endif  // SCORE_SOCOM_IMPL_SERVER_CONNECTOR_IMPL_H
