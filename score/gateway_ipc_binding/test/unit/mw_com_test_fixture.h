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

#ifndef SCORE_GATEWAY_IPC_BINDING_TEST_UNIT_MW_COM_TEST_FIXTURE_H
#define SCORE_GATEWAY_IPC_BINDING_TEST_UNIT_MW_COM_TEST_FIXTURE_H

#include "score/gateway_ipc_binding/test/unit/mw_com_mocks.h"
#include "score/mw/com/impl/com_error.h"
#include "score/mw/com/impl/configuration/lola_event_instance_deployment.h"
#include "score/mw/com/impl/configuration/lola_service_instance_deployment.h"
#include "score/mw/com/impl/configuration/lola_service_instance_id.h"
#include "score/mw/com/impl/configuration/lola_service_type_deployment.h"
#include "score/mw/com/impl/configuration/quality_type.h"
#include "score/mw/com/impl/configuration/service_identifier_type.h"
#include "score/mw/com/impl/configuration/service_instance_deployment.h"
#include "score/mw/com/impl/configuration/service_instance_id.h"
#include "score/mw/com/impl/configuration/service_type_deployment.h"
#include "score/mw/com/impl/handle_type.h"
#include "score/mw/com/impl/instance_identifier.h"
#include "score/mw/com/impl/instance_specifier.h"
#include "score/result/result.h"
#include "score/socom/client_connector.h"
#include "score/socom/client_connector_mock.h"
#include "score/socom/runtime_mock.h"
#include "score/socom/server_connector.h"
#include "score/socom/server_connector_mock.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <score/span.hpp>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace score::testing
{

inline constexpr std::uint16_t kInitialLolaEventId{1U};
inline constexpr std::uint16_t kDefaultLolaSampleSlots{20U};
inline constexpr std::uint8_t kDefaultLolaMaxSubscribers{1U};
inline constexpr std::uint8_t kDefaultLolaMaxConcurrentAllocations{20U};
inline constexpr bool kDefaultLolaEnforceMaxSamples{true};
inline constexpr std::uint8_t kDefaultLolaMaxTracingSubscribers{0U};

struct ServiceDeploymentSpec
{
    std::string_view type_name{"test_type"};
    std::uint16_t service_id{100U};
    std::uint8_t major_version{1U};
    std::uint32_t minor_version{0U};
    std::uint16_t instance_id{1U};
    std::uint16_t sample_slots{kDefaultLolaSampleSlots};
};

class DeployedInstanceHolder
{
  public:
    DeployedInstanceHolder() = default;

    DeployedInstanceHolder(const DeployedInstanceHolder&) = delete;
    DeployedInstanceHolder& operator=(const DeployedInstanceHolder&) = delete;
    DeployedInstanceHolder(DeployedInstanceHolder&&) = delete;
    DeployedInstanceHolder& operator=(DeployedInstanceHolder&&) = delete;

    score::mw::com::impl::InstanceIdentifier MakeIdentifier(const std::string_view specifier,
                                                            const std::initializer_list<std::string_view> event_names,
                                                            const ServiceDeploymentSpec& spec = {})
    {
        score::mw::com::impl::LolaServiceTypeDeployment::EventIdMapping type_events{};
        score::mw::com::impl::LolaServiceInstanceDeployment::EventInstanceMapping instance_events{};
        std::uint16_t next_id{kInitialLolaEventId};
        for (const auto name : event_names)
        {
            std::string event_name{name};
            type_events.emplace(event_name, next_id);
            ++next_id;
            instance_events.emplace(std::move(event_name),
                                    score::mw::com::impl::LolaEventInstanceDeployment{
                                        spec.sample_slots,
                                        kDefaultLolaMaxSubscribers,
                                        kDefaultLolaMaxConcurrentAllocations,
                                        kDefaultLolaEnforceMaxSamples,
                                        kDefaultLolaMaxTracingSubscribers,
                                    });
        }
        const auto& type_deployment = type_deployments_.emplace_back(
            score::mw::com::impl::LolaServiceTypeDeployment{spec.service_id, std::move(type_events), {}});
        const auto& instance_deployment = instance_deployments_.emplace_back(
            score::mw::com::impl::make_ServiceIdentifierType(
                std::string{spec.type_name}, spec.major_version, spec.minor_version),
            score::mw::com::impl::LolaServiceInstanceDeployment{
                score::mw::com::impl::LolaServiceInstanceId{spec.instance_id},
                std::move(instance_events),
                {},
                {},
            },
            score::mw::com::impl::QualityType::kASIL_QM,
            score::mw::com::impl::InstanceSpecifier::Create(std::string{specifier}).value());
        return score::mw::com::impl::make_InstanceIdentifier(instance_deployment, type_deployment);
    }

    score::mw::com::impl::HandleType MakeHandle(const std::string_view specifier,
                                                const std::initializer_list<std::string_view> event_names,
                                                const ServiceDeploymentSpec& spec = {})
    {
        return score::mw::com::impl::make_HandleType(
            MakeIdentifier(specifier, event_names, spec),
            score::mw::com::impl::ServiceInstanceId{score::mw::com::impl::LolaServiceInstanceId{spec.instance_id}});
    }

  private:
    std::deque<score::mw::com::impl::ServiceTypeDeployment> type_deployments_{};
    std::deque<score::mw::com::impl::ServiceInstanceDeployment> instance_deployments_{};
};

struct MockProxyWithEvents
{
    ::testing::NiceMock<Proxy>* proxy{nullptr};
    std::vector<::testing::NiceMock<GenericProxyEvent>*> events{};
};

struct MockProxyWithMethod
{
    ::testing::NiceMock<Proxy>* proxy{nullptr};
    ::testing::NiceMock<ProxyMethod>* method{nullptr};
};

namespace detail
{

class MethodCallStorageBase
{
  public:
    MethodCallStorageBase() = default;
    virtual ~MethodCallStorageBase() = default;
    MethodCallStorageBase(const MethodCallStorageBase&) = delete;
    MethodCallStorageBase& operator=(const MethodCallStorageBase&) = delete;
    MethodCallStorageBase(MethodCallStorageBase&&) = delete;
    MethodCallStorageBase& operator=(MethodCallStorageBase&&) = delete;
};

template <typename InArg, typename ReturnType>
class MethodCallStorage final : public MethodCallStorageBase
{
  public:
    static_assert(std::is_trivially_copyable_v<InArg>, "mw::com method InArg must be trivially copyable");
    static_assert(std::is_trivially_copyable_v<ReturnType>, "mw::com method ReturnType must be trivially copyable");

    InArg in_arg{};
    ReturnType return_value{};

    score::cpp::span<std::byte> InArgSpan() noexcept
    {
        return score::cpp::span<std::byte>{static_cast<std::byte*>(static_cast<void*>(&in_arg)), sizeof(InArg)};
    }

    score::cpp::span<std::byte> ReturnSpan() noexcept
    {
        return score::cpp::span<std::byte>{static_cast<std::byte*>(static_cast<void*>(&return_value)),
                                           sizeof(ReturnType)};
    }
};

}  // namespace detail

template <typename InArg, typename ReturnType>
struct TypedMethodCallBuffers
{
    InArg* in_arg{nullptr};
    ReturnType* return_value{nullptr};
    score::cpp::span<std::byte> in_arg_bytes{};
    score::cpp::span<std::byte> return_bytes{};
};

template <typename InArg, typename ReturnType>
struct MockTypedProxyWithMethod
{
    ::testing::NiceMock<Proxy>* proxy{nullptr};
    ::testing::NiceMock<ProxyMethod>* method{nullptr};
    TypedMethodCallBuffers<InArg, ReturnType> buffers{};
};

struct MockSkeletonWithEvent
{
    ::testing::NiceMock<Skeleton>* skeleton{nullptr};
    ::testing::NiceMock<GenericSkeletonEvent>* event{nullptr};
};

struct MockSkeletonWithEvents
{
    ::testing::NiceMock<Skeleton>* skeleton{nullptr};
    std::vector<::testing::NiceMock<GenericSkeletonEvent>*> events{};
};

struct MockSkeletonWithMethod
{
    ::testing::NiceMock<Skeleton>* skeleton{nullptr};
    ::testing::NiceMock<SkeletonMethod>* method{nullptr};
};

class MwComTestFixture : public ::testing::Test
{
  protected:
    MwComTestFixture()
    {
        ON_CALL(runtime_mock_guard_.GetMock(), GetServiceDiscovery())
            .WillByDefault(::testing::ReturnRef(service_discovery_mock_));
        ON_CALL(runtime_mock_guard_.GetMock(), resolve(::testing::_))
            .WillByDefault(::testing::Return(std::vector<score::mw::com::impl::InstanceIdentifier>{}));
    }

    DeployedInstanceHolder& GetInstanceHolder() noexcept
    {
        return instance_holder_;
    }

    ::testing::NiceMock<RuntimeMock>& GetRuntimeMock() noexcept
    {
        return runtime_mock_guard_.GetMock();
    }

    ::testing::NiceMock<ServiceDiscoveryMock>& GetServiceDiscoveryMock() noexcept
    {
        return service_discovery_mock_;
    }

    ::testing::NiceMock<ProxyBindingFactoryMock>& GetProxyBindingFactoryMock() noexcept
    {
        return proxy_binding_factory_guard_.GetMock();
    }

    ::testing::NiceMock<GenericProxyEventBindingFactoryMock>& GetGenericProxyEventFactoryMock() noexcept
    {
        return generic_proxy_event_factory_guard_.GetMock();
    }

    ::testing::NiceMock<ProxyMethodBindingFactoryMock>& GetProxyMethodFactoryMock() noexcept
    {
        return proxy_method_factory_guard_.GetMock();
    }

    ::testing::NiceMock<SkeletonBindingFactoryMock>& GetSkeletonBindingFactoryMock() noexcept
    {
        return skeleton_binding_factory_guard_.GetMock();
    }

    ::testing::NiceMock<SkeletonEventBindingFactoryMock>& GetGenericSkeletonEventFactoryMock() noexcept
    {
        return generic_skeleton_event_factory_guard_.GetMock();
    }

    ::testing::NiceMock<SkeletonMethodBindingFactoryMock>& GetSkeletonMethodFactoryMock() noexcept
    {
        return skeleton_method_factory_guard_.GetMock();
    }

    void StubInstanceResolved(const std::string_view specifier,
                              const std::initializer_list<std::string_view> events,
                              const ServiceDeploymentSpec& spec)
    {
        const auto expected_specifier = score::mw::com::impl::InstanceSpecifier::Create(std::string{specifier}).value();
        const auto id = instance_holder_.MakeIdentifier(specifier, events, spec);
        ON_CALL(runtime_mock_guard_.GetMock(), resolve(expected_specifier))
            .WillByDefault(::testing::Return(std::vector<score::mw::com::impl::InstanceIdentifier>{id}));
    }

    void StubInstanceNotResolved()
    {
        ON_CALL(runtime_mock_guard_.GetMock(), resolve(::testing::_))
            .WillByDefault(::testing::Return(std::vector<score::mw::com::impl::InstanceIdentifier>{}));
    }

    void StubInstanceNotResolved(const std::string_view specifier)
    {
        const auto expected_specifier = score::mw::com::impl::InstanceSpecifier::Create(std::string{specifier}).value();
        ON_CALL(runtime_mock_guard_.GetMock(), resolve(expected_specifier))
            .WillByDefault(::testing::Return(std::vector<score::mw::com::impl::InstanceIdentifier>{}));
    }

    ::testing::Sequence& GetProxyFactorySequence() noexcept
    {
        return proxy_factory_sequence_;
    }
    ::testing::Sequence& GetSkeletonFactorySequence() noexcept
    {
        return skeleton_factory_sequence_;
    }
    ::testing::Sequence& GetServerConnectorSequence() noexcept
    {
        return server_connector_sequence_;
    }
    ::testing::Sequence& GetClientConnectorSequence() noexcept
    {
        return client_connector_sequence_;
    }

    MockProxyWithEvents ExpectProxyWithEvents(const std::initializer_list<std::string_view> event_names)
    {
        auto proxy_mock = std::make_unique<::testing::NiceMock<Proxy>>();
        auto* const proxy_ptr = proxy_mock.get();
        ON_CALL(*proxy_ptr, IsEventProvided(::testing::_)).WillByDefault(::testing::Return(false));
        MockProxyWithEvents mocks{proxy_ptr, {}};
        mocks.events.reserve(event_names.size());
        for (const auto event_name : event_names)
        {
            auto event_mock = std::make_unique<::testing::NiceMock<GenericProxyEvent>>();
            mocks.events.push_back(event_mock.get());
            EXPECT_CALL(*proxy_ptr, IsEventProvided(event_name))
                .WillOnce(::testing::Return(true))
                .RetiresOnSaturation();
            EXPECT_CALL(GetGenericProxyEventFactoryMock(),
                        Create(::testing::_, ::testing::Ref(*proxy_ptr), event_name, ::testing::_))
                .WillOnce(::testing::Return(::testing::ByMove(std::move(event_mock))))
                .RetiresOnSaturation();
        }
        EXPECT_CALL(GetProxyBindingFactoryMock(), Create(::testing::_))
            .InSequence(proxy_factory_sequence_)
            .WillOnce(::testing::Return(::testing::ByMove(std::move(proxy_mock))))
            .RetiresOnSaturation();
        return mocks;
    }

    ::testing::NiceMock<GenericProxyEvent>* ExpectProxyWithEvent(const std::string_view event_name)
    {
        return ExpectProxyWithEvents({event_name}).events.front();
    }

    void ExpectProxyCreationFailure()
    {
        EXPECT_CALL(GetProxyBindingFactoryMock(), Create(::testing::_))
            .InSequence(proxy_factory_sequence_)
            .WillOnce(::testing::Return(::testing::ByMove(std::unique_ptr<score::mw::com::impl::ProxyBinding>{})))
            .RetiresOnSaturation();
    }

    MockProxyWithMethod ExpectProxyWithMethod(const std::string_view method_name = {})
    {
        auto proxy_mock = std::make_unique<::testing::NiceMock<Proxy>>();
        auto* const proxy_ptr = proxy_mock.get();
        auto method_mock = std::make_unique<::testing::NiceMock<ProxyMethod>>();
        const MockProxyWithMethod mocks{proxy_ptr, method_mock.get()};
        EXPECT_CALL(GetProxyBindingFactoryMock(), Create(::testing::_))
            .InSequence(proxy_factory_sequence_)
            .WillOnce(::testing::Return(::testing::ByMove(std::move(proxy_mock))))
            .RetiresOnSaturation();
        if (method_name.empty())
        {
            EXPECT_CALL(
                GetProxyMethodFactoryMock(),
                Create(
                    ::testing::_, ::testing::Ref(*proxy_ptr), ::testing::_, ::testing::_, ::testing::_, ::testing::_))
                .WillOnce(::testing::Return(::testing::ByMove(std::move(method_mock))))
                .RetiresOnSaturation();
        }
        else
        {
            EXPECT_CALL(
                GetProxyMethodFactoryMock(),
                Create(::testing::_, ::testing::Ref(*proxy_ptr), method_name, ::testing::_, ::testing::_, ::testing::_))
                .WillOnce(::testing::Return(::testing::ByMove(std::move(method_mock))))
                .RetiresOnSaturation();
        }
        return mocks;
    }

    template <typename InArg, typename ReturnType>
    TypedMethodCallBuffers<InArg, ReturnType> AllocateMethodCallBuffers()
    {
        auto storage = std::make_unique<detail::MethodCallStorage<InArg, ReturnType>>();
        const TypedMethodCallBuffers<InArg, ReturnType> buffers{
            &storage->in_arg,
            &storage->return_value,
            storage->InArgSpan(),
            storage->ReturnSpan(),
        };
        method_call_buffers_.push_back(std::move(storage));
        return buffers;
    }

    template <typename InArg, typename ReturnType>
    MockTypedProxyWithMethod<InArg, ReturnType> ExpectTypedProxyWithMethod(const std::string_view method_name = {})
    {
        const auto mocks = ExpectProxyWithMethod(method_name);
        const auto buffers = AllocateMethodCallBuffers<InArg, ReturnType>();
        ON_CALL(*mocks.method, GetInArgsBuffer(::testing::_)).WillByDefault(::testing::Return(buffers.in_arg_bytes));
        ON_CALL(*mocks.method, GetReturnValueBuffer(::testing::_))
            .WillByDefault(::testing::Return(buffers.return_bytes));
        return MockTypedProxyWithMethod<InArg, ReturnType>{mocks.proxy, mocks.method, buffers};
    }

    MockSkeletonWithEvents ExpectSkeletonWithEvents(const std::initializer_list<std::string_view> event_names)
    {
        auto skel_mock = std::make_unique<::testing::NiceMock<Skeleton>>();
        auto* const skel_ptr = skel_mock.get();
        MockSkeletonWithEvents mocks{skel_ptr, {}};
        mocks.events.reserve(event_names.size());
        EXPECT_CALL(GetSkeletonBindingFactoryMock(), Create(::testing::_))
            .InSequence(skeleton_factory_sequence_)
            .WillOnce(::testing::Return(::testing::ByMove(std::move(skel_mock))))
            .RetiresOnSaturation();
        for (const auto event_name : event_names)
        {
            auto event_mock = std::make_unique<::testing::NiceMock<GenericSkeletonEvent>>();
            mocks.events.push_back(event_mock.get());
            EXPECT_CALL(GetGenericSkeletonEventFactoryMock(),
                        Create(::testing::_, ::testing::Ref(*skel_ptr), event_name, ::testing::_))
                .WillOnce(::testing::Return(::testing::ByMove(std::move(event_mock))))
                .RetiresOnSaturation();
        }
        return mocks;
    }

    MockSkeletonWithEvent ExpectSkeletonWithEvent(const std::string_view event_name)
    {
        const auto mocks = ExpectSkeletonWithEvents({event_name});
        return MockSkeletonWithEvent{mocks.skeleton, mocks.events.front()};
    }

    void ExpectSkeletonCreationFailure()
    {
        EXPECT_CALL(GetSkeletonBindingFactoryMock(), Create(::testing::_))
            .InSequence(skeleton_factory_sequence_)
            .WillOnce(::testing::Return(::testing::ByMove(std::unique_ptr<score::mw::com::impl::SkeletonBinding>{})))
            .RetiresOnSaturation();
    }

    MockSkeletonWithMethod ExpectSkeletonWithMethod(const std::string_view method_name = {})
    {
        auto skel_mock = std::make_unique<::testing::NiceMock<Skeleton>>();
        auto* const skel_ptr = skel_mock.get();
        auto method_mock = std::make_unique<::testing::NiceMock<SkeletonMethod>>();
        const MockSkeletonWithMethod mocks{skel_ptr, method_mock.get()};
        EXPECT_CALL(GetSkeletonBindingFactoryMock(), Create(::testing::_))
            .InSequence(skeleton_factory_sequence_)
            .WillOnce(::testing::Return(::testing::ByMove(std::move(skel_mock))))
            .RetiresOnSaturation();
        if (method_name.empty())
        {
            EXPECT_CALL(
                GetSkeletonMethodFactoryMock(),
                Create(::testing::_, ::testing::Ref(*skel_ptr), ::testing::_, ::testing::_, ::testing::_, ::testing::_))
                .WillOnce(::testing::Return(::testing::ByMove(std::move(method_mock))))
                .RetiresOnSaturation();
        }
        else
        {
            EXPECT_CALL(
                GetSkeletonMethodFactoryMock(),
                Create(::testing::_, ::testing::Ref(*skel_ptr), method_name, ::testing::_, ::testing::_, ::testing::_))
                .WillOnce(::testing::Return(::testing::ByMove(std::move(method_mock))))
                .RetiresOnSaturation();
        }
        return mocks;
    }

    ::testing::NiceMock<socom::ServerConnectorMock>* ExpectServerConnectorCreated(
        socom::DisabledServerConnector::Callbacks* const out_callbacks = nullptr)
    {
        auto sc_mock = std::make_unique<::testing::NiceMock<socom::ServerConnectorMock>>();
        auto* const sc_ptr = sc_mock.get();
        ON_CALL(*sc_ptr, Enable()).WillByDefault(::testing::Return(sc_ptr));
        ON_CALL(*sc_ptr, Disable()).WillByDefault(::testing::Return(sc_ptr));
        EXPECT_CALL(socom_runtime_, MakeServerConnector(::testing::_, ::testing::_, ::testing::_))
            .InSequence(server_connector_sequence_)
            .WillOnce(
                [sc = std::move(sc_mock), out_callbacks](const socom::ServerServiceInterfaceDefinition&,
                                                         const socom::ServiceInstance&,
                                                         socom::DisabledServerConnector::Callbacks callbacks) mutable
                    -> score::Result<socom::DisabledServerConnector::Uptr> {
                    if (out_callbacks != nullptr)
                    {
                        *out_callbacks = std::move(callbacks);
                    }
                    return std::move(sc);
                })
            .RetiresOnSaturation();
        return sc_ptr;
    }

    void ExpectServerConnectorCreationFailure(const socom::Error error = socom::Error::kRuntimeErrorRequestRejected)
    {
        EXPECT_CALL(socom_runtime_, MakeServerConnector(::testing::_, ::testing::_, ::testing::_))
            .InSequence(server_connector_sequence_)
            .WillOnce(::testing::Return(score::MakeUnexpected(error)))
            .RetiresOnSaturation();
    }

    static void StubEnableFiresCallbacks(::testing::NiceMock<socom::ServerConnectorMock>& connector,
                                         std::function<void(socom::EnabledServerConnector&)> on_enable)
    {
        ON_CALL(connector, Enable())
            .WillByDefault([&connector, on_enable = std::move(on_enable)]() -> socom::EnabledServerConnector* {
                if (on_enable)
                {
                    on_enable(connector);
                }
                return &connector;
            });
    }

    static void StubEnableSubscribesEvents(::testing::NiceMock<socom::ServerConnectorMock>& connector,
                                           socom::DisabledServerConnector::Callbacks& callbacks,
                                           const std::initializer_list<socom::EventId> event_ids)
    {
        const std::vector<socom::EventId> ids{event_ids};
        StubEnableFiresCallbacks(connector, [&callbacks, ids](socom::EnabledServerConnector& enabled) {
            for (const auto id : ids)
            {
                callbacks.on_event_subscription_change(enabled, id, socom::EventState::kSubscribed);
            }
        });
    }

    ::testing::NiceMock<socom::ClientConnectorMock>* ExpectClientConnectorCreated(
        socom::ClientConnector::Callbacks* const out_callbacks = nullptr)
    {
        auto cc_mock = std::make_unique<::testing::NiceMock<socom::ClientConnectorMock>>();
        auto* const cc_ptr = cc_mock.get();
        EXPECT_CALL(socom_runtime_, MakeClientConnector(::testing::_, ::testing::_, ::testing::_))
            .InSequence(client_connector_sequence_)
            .WillOnce([cc = std::move(cc_mock), out_callbacks](const socom::ServiceInterfaceDefinition&,
                                                               const socom::ServiceInstance&,
                                                               socom::ClientConnector::Callbacks callbacks) mutable
                          -> score::Result<socom::ClientConnector::Uptr> {
                if (out_callbacks != nullptr)
                {
                    *out_callbacks = std::move(callbacks);
                }
                return std::move(cc);
            })
            .RetiresOnSaturation();
        return cc_ptr;
    }

    void ExpectClientConnectorCreationFailure(const socom::Error error = socom::Error::kRuntimeErrorRequestRejected)
    {
        EXPECT_CALL(socom_runtime_, MakeClientConnector(::testing::_, ::testing::_, ::testing::_))
            .InSequence(client_connector_sequence_)
            .WillOnce(::testing::Return(score::MakeUnexpected(error)))
            .RetiresOnSaturation();
    }

    ::testing::StrictMock<socom::RuntimeMock> socom_runtime_{};

  private:
    DeployedInstanceHolder instance_holder_{};
    std::vector<std::unique_ptr<detail::MethodCallStorageBase>> method_call_buffers_{};
    ::testing::Sequence proxy_factory_sequence_{};
    ::testing::Sequence skeleton_factory_sequence_{};
    ::testing::Sequence server_connector_sequence_{};
    ::testing::Sequence client_connector_sequence_{};
    ::testing::NiceMock<ServiceDiscoveryMock> service_discovery_mock_{};
    RuntimeMockGuard runtime_mock_guard_{};
    ProxyBindingFactoryMockGuard proxy_binding_factory_guard_{};
    GenericProxyEventBindingFactoryMockGuard generic_proxy_event_factory_guard_{};
    ProxyMethodBindingFactoryMockGuard proxy_method_factory_guard_{};
    SkeletonBindingFactoryMockGuard skeleton_binding_factory_guard_{};
    SkeletonEventBindingFactoryMockGuard generic_skeleton_event_factory_guard_{};
    SkeletonMethodBindingFactoryMockGuard skeleton_method_factory_guard_{};
};

}  // namespace score::testing

#endif  // SCORE_GATEWAY_IPC_BINDING_TEST_UNIT_MW_COM_TEST_FIXTURE_H
