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
#ifndef SCORE_SOCOM_IMPL_CLIENT_CONNECTOR_IMPL_H
#define SCORE_SOCOM_IMPL_CLIENT_CONNECTOR_IMPL_H

#include "score/socom/client_connector.h"
#include "score/socom/impl/endpoint.h"
#include "score/socom/impl/messages.h"
#include "score/socom/impl/runtime_registration.h"
#include "score/socom/impl/temporary_thread_id_add.h"
#include "score/socom/service_interface_identifier.h"

#include <functional>
#include <future>
#include <mutex>
#include <optional>
#include <utility>

namespace score::socom
{

class RuntimeImpl;

namespace client_connector
{

class Impl final : public ClientConnector
{
  public:
    using Endpoint = ClientConnectorEndpoint;

    using ServerIndication = std::function<void(const ::score::socom::ServerConnectorListenEndpoint&)>;

    Impl(ServiceInterfaceDefinition configuration, ServiceInstance instance, ClientConnector::Callbacks callbacks);
    Impl(const Impl&) = delete;
    Impl(Impl&&) = delete;
    Impl& operator=(const Impl&) = delete;
    Impl& operator=(Impl&&) = delete;

    ~Impl() noexcept override;

    // ClientConnector interface
    Result<WritablePayload> AllocateMethodCallPayload(MethodId method_id) noexcept override;
    message::SubscribeEvent::ReturnType SubscribeEvent(EventId client_id, EventMode mode) const noexcept override;
    message::UnsubscribeEvent::ReturnType UnsubscribeEvent(EventId client_id) const noexcept override;
    message::RequestEventUpdate::ReturnType RequestEventUpdate(EventId client_id) const noexcept override;
    message::CallMethod::ReturnType CallMethod(MethodId client_id,
                                               Payload payload,
                                               MethodCallReplyDataOpt reply_data) const noexcept override;
    const ServiceInterfaceDefinition& GetConfiguration() const noexcept override;
    const ServiceInstance& GetServiceInstance() const noexcept override;
    bool IsServiceAvailable() const noexcept override;

    // Endpoint API
    message::ServiceStateChange::ReturnType Receive(message::ServiceStateChange message);
    message::UpdateEvent::ReturnType Receive(message::UpdateEvent message);
    message::UpdateRequestedEvent::ReturnType Receive(message::UpdateRequestedEvent message);
    message::AllocateEventPayload::ReturnType Receive(message::AllocateEventPayload message);

    ServerIndication MakeOnServerUpdateCallback();
    void SetRegistration(Registration registration);

  private:
    template <typename ReturnType, typename F>
    ReturnType LockServer(const F& on_server_locked) const;

    bool SetIdMappingsAndServer(const message::ConnectReturn& connect_return);

    WeakReferenceToken CreateWeakBlockToken() const;

    template <typename MessageType>
    typename MessageType::ReturnType Send(MessageType message) const;

    const ServiceInterfaceDefinition configuration_;
    const ServiceInstance instance_;
    const ClientConnector::Callbacks callbacks_;
#ifdef WITH_SOCOM_DEADLOCK_DETECTION
    mutable DeadlockDetector deadlock_detector_;
#endif
    mutable std::mutex mutex_;
    std::promise<void> stop_complete_promise_;
    ReferenceToken stop_block_token_;                // Protected by mutex_
    std::optional<ServerConnectorEndpoint> server_;  // Protected by mutex_
    Registration registration_;                      // Protected by mutex_
};

template <typename ReturnType, typename F>
ReturnType Impl::LockServer(const F& on_server_locked) const
{
    std::unique_lock<std::mutex> lock{mutex_};
    const auto locked_server = server_;
    lock.unlock();

    if (locked_server)
    {
        return on_server_locked(*locked_server);
    }
    return MakeUnexpected(Error::kRuntimeErrorServiceNotAvailable);
}

template <typename MessageType>
typename MessageType::ReturnType Impl::Send(MessageType message) const
{
    return LockServer<typename MessageType::ReturnType>([&message](const ServerConnectorEndpoint& server) {
        return server.Send(std::move(message));
    });
}

}  // namespace client_connector
}  // namespace score::socom

#endif  // SCORE_SOCOM_IMPL_CLIENT_CONNECTOR_IMPL_H
