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
#ifndef SCORE_SOCOM_IMPL_ENDPOINT_H
#define SCORE_SOCOM_IMPL_ENDPOINT_H

#include "score/socom/reference_token.h"

#include <utility>

namespace score::socom
{

template <typename T>
class Endpoint
{
  public:
    explicit Endpoint(T& connector, ReferenceToken reference_token)
        : connector_{&connector}, reference_token_{std::move(reference_token)}
    {
    }

    template <typename MessageType>
    typename MessageType::ReturnType Send(MessageType message) const
    {
        return connector_->Receive(std::move(message));
    }

  private:
    T* connector_;
    ReferenceToken reference_token_;
};

namespace client_connector
{
class Impl;
}  // namespace client_connector

namespace server_connector
{
class Impl;
class ClientConnection;
}  // namespace server_connector

using ServerConnectorEndpoint = Endpoint<::score::socom::server_connector::ClientConnection>;
using ClientConnectorEndpoint = Endpoint<::score::socom::client_connector::Impl>;
using ServerConnectorListenEndpoint = Endpoint<::score::socom::server_connector::Impl>;

}  // namespace score::socom

#endif  // SCORE_SOCOM_IMPL_ENDPOINT_H
