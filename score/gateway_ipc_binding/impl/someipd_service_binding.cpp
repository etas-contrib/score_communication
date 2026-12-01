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
#include "score/gateway_ipc_binding/impl/someipd_service_binding.h"

#include "score/gateway_ipc_binding/error.h"
#include "score/gateway_ipc_binding/impl/service_binding.h"
#include "score/mw/com/types.h"
#include "score/mw/log/logging.h"

#include <string_view>
#include <utility>

namespace score::gateway_ipc_binding::mw_com
{
namespace
{

/// \brief Log prefix shared by the whole binding.
constexpr std::string_view kLogTag{"[gateway_ipc_binding]"};

static_assert(ServiceConfiguration{} == ServiceConfiguration{},
              "ServiceConfiguration equality must be constexpr-evaluable");
static_assert(!(ServiceConfiguration{} != ServiceConfiguration{}),
              "ServiceConfiguration inequality must be constexpr-evaluable");

}  // namespace

SomeipdServiceProvider::SomeipdServiceProvider(ConstructionToken, SomeipdServiceSkeleton skeleton) noexcept
    : skeleton_{std::move(skeleton)}
{
}

SomeipdServiceProvider::~SomeipdServiceProvider() noexcept = default;

Result<std::unique_ptr<SomeipdServiceProvider>> SomeipdServiceProvider::Create(
    const std::string& instance_specifier,
    AddServiceConfigurationHandler add_service_configuration_handler) noexcept
{
    if (!add_service_configuration_handler)
    {
        score::mw::log::LogError() << kLogTag << "Cannot create SomeipdService provider with an empty handler";
        return MakeUnexpected(MwComBindingError::kLogicErrorInvalidServiceConfiguration);
    }

    auto specifier = MakeInstanceSpecifier(instance_specifier);
    if (!specifier.has_value())
    {
        return MakeUnexpected<std::unique_ptr<SomeipdServiceProvider>>(std::move(specifier).error());
    }

    auto skeleton = SomeipdServiceSkeleton::Create(specifier.value());
    if (!skeleton.has_value())
    {
        score::mw::log::LogError() << kLogTag << "Failed to create SomeipdService skeleton for" << instance_specifier
                                   << ":" << skeleton.error();
        return MakeUnexpected(MwComBindingError::kRuntimeErrorSomeipdServiceCreationFailed);
    }

    auto provider = std::make_unique<SomeipdServiceProvider>(ConstructionToken{}, std::move(skeleton).value());
    const auto registered = provider->skeleton_.add_service_configuration.RegisterHandler(
        [handler = std::move(add_service_configuration_handler)](bool& result,
                                                                 const ServiceConfiguration& configuration) {
            result = handler(configuration);
        });
    if (!registered.has_value())
    {
        score::mw::log::LogError() << kLogTag
                                   << "Failed to register AddServiceConfiguration handler:" << registered.error();
        return MakeUnexpected(MwComBindingError::kRuntimeErrorSomeipdServiceCreationFailed);
    }

    return provider;
}

Result<void> SomeipdServiceProvider::Offer() noexcept
{
    const auto offered = skeleton_.OfferService();
    if (!offered.has_value())
    {
        score::mw::log::LogError() << kLogTag << "Failed to offer SomeipdService:" << offered.error();
        return MakeUnexpected(MwComBindingError::kRuntimeErrorSomeipdServiceOfferFailed);
    }
    return {};
}

SomeipdServiceConsumer::SomeipdServiceConsumer(
    ConstructionToken,
    std::unique_ptr<const ServiceConfiguration> service_configuration) noexcept
    : service_configuration_{std::move(service_configuration)}
{
}

Result<std::unique_ptr<SomeipdServiceConsumer>> SomeipdServiceConsumer::Create(
    const std::string& instance_specifier,
    const ServiceConfiguration& service_configuration) noexcept
{
    auto specifier = MakeInstanceSpecifier(instance_specifier);
    if (!specifier.has_value())
    {
        return MakeUnexpected<std::unique_ptr<SomeipdServiceConsumer>>(std::move(specifier).error());
    }

    auto deployed = CheckInstanceIsDeployed(specifier.value(), instance_specifier);
    if (!deployed.has_value())
    {
        return MakeUnexpected<std::unique_ptr<SomeipdServiceConsumer>>(std::move(deployed).error());
    }

    auto owned_configuration = std::make_unique<const ServiceConfiguration>(service_configuration);
    auto consumer = std::make_unique<SomeipdServiceConsumer>(ConstructionToken{}, std::move(owned_configuration));

    // The handler can already be invoked from within StartFindService on this very thread. The
    // consumer is fully constructed at this point, so that is safe.
    auto find_handle = SomeipdServiceProxy::StartFindService(
        [raw_consumer = consumer.get()](auto handles, auto) noexcept {
            raw_consumer->OnFindService(std::move(handles));
        },
        std::move(specifier).value());
    if (!find_handle.has_value())
    {
        score::mw::log::LogError() << kLogTag << "Failed to start service discovery for SomeipdService"
                                   << instance_specifier << ":" << find_handle.error();
        return MakeUnexpected(MwComBindingError::kRuntimeErrorSomeipdServiceFindFailed);
    }

    const std::lock_guard<std::mutex> lock{consumer->mutex_};
    consumer->find_handle_ = std::move(find_handle).value();
    return consumer;
}

SomeipdServiceConsumer::~SomeipdServiceConsumer() noexcept
{
    // Stop discovery first so no new handler can start while the proxy is destroyed below.
    std::optional<score::mw::com::FindServiceHandle> find_handle{};
    {
        const std::lock_guard<std::mutex> lock{mutex_};
        stopping_ = true;
        ++discovery_epoch_;
        std::swap(find_handle, find_handle_);
    }
    if (find_handle.has_value())
    {
        const auto stopped = SomeipdServiceProxy::StopFindService(find_handle.value());
        if (!stopped.has_value())
        {
            score::mw::log::LogError() << kLogTag
                                       << "Failed to stop service discovery for SomeipdService:" << stopped.error();
        }
    }

    std::optional<SomeipdServiceProxy> proxy_to_destroy{};
    {
        const std::lock_guard<std::mutex> lock{mutex_};
        active_handle_.reset();
        connected_.store(false);
        std::swap(proxy_to_destroy, proxy_);
    }
    proxy_to_destroy.reset();
}

bool SomeipdServiceConsumer::IsConnected() const noexcept
{
    return connected_.load();
}

void SomeipdServiceConsumer::OnFindService(
    score::mw::com::ServiceHandleContainer<score::mw::com::HandleType> handles) noexcept
{
    std::optional<SomeipdServiceProxy> outdated_proxy{};

    if (handles.empty())
    {
        {
            const std::lock_guard<std::mutex> lock{mutex_};
            ++discovery_epoch_;
            active_handle_.reset();
            connected_.store(false);
            std::swap(outdated_proxy, proxy_);
        }
        outdated_proxy.reset();
        score::mw::log::LogInfo() << kLogTag << "SomeipdService is gone, peer is not connected anymore";
        return;
    }

    const auto& target_handle = handles.front();
    std::uint64_t expected_epoch{0U};
    {
        const std::lock_guard<std::mutex> lock{mutex_};
        if (stopping_)
        {
            return;
        }
        if (connected_.load() && active_handle_.has_value() && (*active_handle_ == target_handle))
        {
            return;
        }
        expected_epoch = ++discovery_epoch_;
        active_handle_.reset();
        connected_.store(false);
        std::swap(outdated_proxy, proxy_);
    }
    // Proxy construction, destruction, and synchronous RPC calls must run outside mutex_ to avoid
    // inverting lock order with mw::com's service-discovery lock.
    outdated_proxy.reset();

    auto created = SomeipdServiceProxy::Create(target_handle);
    if (!created.has_value())
    {
        score::mw::log::LogError() << kLogTag << "Failed to create SomeipdService proxy:" << created.error();
        return;
    }
    std::optional<SomeipdServiceProxy> candidate_proxy{std::move(created).value()};

    bool superseded{false};
    {
        const std::lock_guard<std::mutex> lock{mutex_};
        superseded = stopping_ || (discovery_epoch_ != expected_epoch);
    }
    if (superseded)
    {
        candidate_proxy.reset();
        return;
    }

    // Destroy reply before moving or resetting candidate_proxy: reply's deleter references the
    // proxy's method instance.
    bool accepted{false};
    {
        const auto reply = candidate_proxy->add_service_configuration(*service_configuration_);
        accepted = reply.has_value() && *reply.value();
    }

    if (!accepted)
    {
        candidate_proxy.reset();
        score::mw::log::LogError() << kLogTag << "AddServiceConfiguration failed or was rejected";
        return;
    }

    bool connected_now{false};
    {
        const std::lock_guard<std::mutex> lock{mutex_};
        if (!stopping_ && (discovery_epoch_ == expected_epoch))
        {
            std::swap(proxy_, candidate_proxy);
            active_handle_.emplace(target_handle);
            connected_.store(true);
            connected_now = true;
        }
    }
    candidate_proxy.reset();

    if (connected_now)
    {
        score::mw::log::LogInfo() << kLogTag << "SomeipdService found, peer is connected";
    }
}

}  // namespace score::gateway_ipc_binding::mw_com
