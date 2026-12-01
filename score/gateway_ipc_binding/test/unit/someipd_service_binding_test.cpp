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
#include "score/gateway_ipc_binding/test/unit/ipc_binding_test_fixture.h"
#include "score/mw/com/impl/com_error.h"
#include "score/mw/com/impl/configuration/quality_type.h"
#include "score/mw/com/impl/find_service_handle.h"
#include "score/mw/com/impl/find_service_handler.h"
#include "score/mw/com/impl/handle_type.h"
#include "score/mw/com/impl/instance_specifier.h"
#include "score/mw/com/impl/methods/skeleton_method_binding.h"
#include "score/result/result.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>

namespace score::gateway_ipc_binding::mw_com
{
namespace
{

using ::testing::_;
using ::testing::An;
using ::testing::Return;
using ::testing::TypedEq;

constexpr std::size_t kFindHandleUid{7U};
constexpr std::uint16_t kFirstPeerInstanceId{1U};
constexpr std::uint16_t kSecondPeerInstanceId{2U};
constexpr std::uint16_t kSampleServiceIdA{0x1234U};
constexpr std::uint16_t kSampleServiceIdB{0x8001U};
constexpr std::uint16_t kSampleEventIdA{0x0001U};
constexpr std::uint16_t kSampleEventIdB{0xFFFFU};
constexpr std::uint32_t kSamplePayloadSizeA{64U};
constexpr std::uint32_t kSamplePayloadSizeB{4096U};
constexpr std::size_t kExpectedMethodNameIndex{0U};
constexpr std::chrono::milliseconds kReentrantCallbackTimeout{1500};
constexpr std::byte kMutatedGatewayConfigByte{0x81U};

constexpr std::array<std::byte, 5U> kGatewayConfigBytes{
    std::byte{0x00U},
    std::byte{0x7FU},
    std::byte{0x80U},
    std::byte{0xFFU},
    std::byte{0x5AU},
};

// Compile-time verification (C1) of constexpr equality/inequality on wire types.
constexpr BridgedEventSize kConstexprEventA{kSampleServiceIdA, kSampleEventIdA, kSamplePayloadSizeA};
constexpr BridgedEventSize kConstexprEventSame{kSampleServiceIdA, kSampleEventIdA, kSamplePayloadSizeA};
constexpr BridgedEventSize kConstexprEventDiffService{kSampleServiceIdB, kSampleEventIdA, kSamplePayloadSizeA};
constexpr BridgedEventSize kConstexprEventDiffEvent{kSampleServiceIdA, kSampleEventIdB, kSamplePayloadSizeA};
constexpr BridgedEventSize kConstexprEventDiffPayload{kSampleServiceIdA, kSampleEventIdA, kSamplePayloadSizeB};
static_assert(kConstexprEventA == kConstexprEventSame);
static_assert(!(kConstexprEventA != kConstexprEventSame));
static_assert(!(kConstexprEventA == kConstexprEventDiffService));
static_assert(kConstexprEventA != kConstexprEventDiffService);
static_assert(!(kConstexprEventA == kConstexprEventDiffEvent));
static_assert(kConstexprEventA != kConstexprEventDiffEvent);
static_assert(!(kConstexprEventA == kConstexprEventDiffPayload));
static_assert(kConstexprEventA != kConstexprEventDiffPayload);
static_assert(noexcept(kConstexprEventA == kConstexprEventSame));
static_assert(noexcept(kConstexprEventA != kConstexprEventSame));

constexpr ServiceConfiguration MakeConstexprConfiguration(const std::byte first_byte,
                                                          const BridgedEventSize& first_event) noexcept
{
    ServiceConfiguration cfg{};
    cfg.gateway_config.size = 1U;
    cfg.gateway_config.data[0U] = first_byte;
    cfg.event_sizes.size = 1U;
    cfg.event_sizes.data[0U] = first_event;
    return cfg;
}

constexpr ServiceConfiguration kConstexprConfigA{MakeConstexprConfiguration(std::byte{0x5AU}, kConstexprEventA)};
constexpr ServiceConfiguration kConstexprConfigSame{MakeConstexprConfiguration(std::byte{0x5AU}, kConstexprEventSame)};
constexpr ServiceConfiguration kConstexprConfigDiffBytes{
    MakeConstexprConfiguration(std::byte{0xA5U}, kConstexprEventA)};
constexpr ServiceConfiguration kConstexprConfigDiffEvent{
    MakeConstexprConfiguration(std::byte{0x5AU}, kConstexprEventDiffPayload)};
static_assert(kConstexprConfigA == kConstexprConfigSame);
static_assert(!(kConstexprConfigA != kConstexprConfigSame));
static_assert(!(kConstexprConfigA == kConstexprConfigDiffBytes));
static_assert(kConstexprConfigA != kConstexprConfigDiffBytes);
static_assert(!(kConstexprConfigA == kConstexprConfigDiffEvent));
static_assert(kConstexprConfigA != kConstexprConfigDiffEvent);
static_assert(noexcept(kConstexprConfigA == kConstexprConfigSame));
static_assert(noexcept(kConstexprConfigA != kConstexprConfigSame));

void PopulateConfiguration(ServiceConfiguration& cfg) noexcept
{
    cfg.gateway_config.size = kGatewayConfigBytes.size();
    for (std::size_t i = 0U; i < kGatewayConfigBytes.size(); ++i)
    {
        cfg.gateway_config.data[i] = kGatewayConfigBytes[i];
    }
    cfg.event_sizes.size = 2U;
    cfg.event_sizes.data[0U] = BridgedEventSize{kSampleServiceIdA, kSampleEventIdA, kSamplePayloadSizeA};
    cfg.event_sizes.data[1U] = BridgedEventSize{kSampleServiceIdB, kSampleEventIdB, kSamplePayloadSizeB};
}

std::unique_ptr<ServiceConfiguration> MakePopulatedConfiguration()
{
    auto cfg = std::make_unique<ServiceConfiguration>();
    PopulateConfiguration(*cfg);
    return cfg;
}

std::unique_ptr<std::array<ServiceConfiguration, 2U>> MakePaddedConfigurationArena()
{
    auto arena = std::make_unique<std::array<ServiceConfiguration, 2U>>();
    PopulateConfiguration((*arena)[0U]);
    return arena;
}

std::weak_ptr<int> AttachProxyLifetimeCanary(::testing::NiceMock<score::testing::Proxy>& proxy)
{
    auto canary = std::make_shared<int>(1);
    const std::weak_ptr<int> weak_canary{canary};
    ON_CALL(proxy, IsEventProvided(_)).WillByDefault([owned_canary = std::move(canary)](std::string_view) {
        static_cast<void>(owned_canary);
        return false;
    });
    return weak_canary;
}

using SomeipdServiceBindingTest = IpcBindingTestFixture;

TEST_F(SomeipdServiceBindingTest, WireTypesEnforceFieldEqualityInequalityAndCorruptedSizeBounds)
{
    RecordTrace(
        "GatewayIpcBinding.CR_GatewayIpcBinding_ConnectsServiceConnectors",
        "BridgedEventSize and ServiceConfiguration wire structures populated with valid and out-of-bounds sizes",
        "Comparing structures for equality and inequality across field mutations and corrupted sizes",
        "Matching wire values compare equal, differing fields or out-of-bounds sizes compare unequal");

    static_assert(std::is_trivially_copyable_v<BridgedEventSize>);
    static_assert(std::is_trivially_copyable_v<ServiceConfiguration>);

    const BridgedEventSize base{kSampleServiceIdA, kSampleEventIdA, kSamplePayloadSizeA};
    const BridgedEventSize same{kSampleServiceIdA, kSampleEventIdA, kSamplePayloadSizeA};
    const BridgedEventSize diff_service{kSampleServiceIdB, kSampleEventIdA, kSamplePayloadSizeA};
    const BridgedEventSize diff_event{kSampleServiceIdA, kSampleEventIdB, kSamplePayloadSizeA};
    const BridgedEventSize diff_payload{kSampleServiceIdA, kSampleEventIdA, kSamplePayloadSizeB};

    EXPECT_TRUE(base == same);
    EXPECT_FALSE(base != same);
    EXPECT_FALSE(base == diff_service);
    EXPECT_TRUE(base != diff_service);
    EXPECT_FALSE(base == diff_event);
    EXPECT_TRUE(base != diff_event);
    EXPECT_FALSE(base == diff_payload);
    EXPECT_TRUE(base != diff_payload);

    const auto lhs_arena = MakePaddedConfigurationArena();
    const auto rhs_arena = MakePaddedConfigurationArena();
    auto& cfg_lhs = (*lhs_arena)[0U];
    auto& cfg_rhs = (*rhs_arena)[0U];
    EXPECT_TRUE(cfg_lhs == cfg_rhs);
    EXPECT_FALSE(cfg_lhs != cfg_rhs);

    cfg_rhs.gateway_config.data[2U] = kMutatedGatewayConfigByte;
    EXPECT_FALSE(cfg_lhs == cfg_rhs);
    EXPECT_TRUE(cfg_lhs != cfg_rhs);
    cfg_rhs.gateway_config.data[2U] = kGatewayConfigBytes[2U];

    cfg_rhs.event_sizes.data[1U].max_payload_size = kSamplePayloadSizeA;
    EXPECT_FALSE(cfg_lhs == cfg_rhs);
    EXPECT_TRUE(cfg_lhs != cfg_rhs);
    cfg_rhs.event_sizes.data[1U].max_payload_size = kSamplePayloadSizeB;
    ASSERT_TRUE(cfg_lhs == cfg_rhs);

    cfg_lhs.gateway_config.size = kMaxServiceConfigurationSize + 1U;
    cfg_rhs.gateway_config.size = kMaxServiceConfigurationSize + 1U;
    EXPECT_FALSE(cfg_lhs == cfg_rhs);
    EXPECT_TRUE(cfg_lhs != cfg_rhs);
    cfg_lhs.gateway_config.size = kGatewayConfigBytes.size();
    cfg_rhs.gateway_config.size = kGatewayConfigBytes.size();

    cfg_lhs.event_sizes.size = BridgedEventSizes::kMaxSize + 1U;
    cfg_rhs.event_sizes.size = BridgedEventSizes::kMaxSize + 1U;
    EXPECT_FALSE(cfg_lhs == cfg_rhs);
    EXPECT_TRUE(cfg_lhs != cfg_rhs);
}

TEST_F(SomeipdServiceBindingTest, ProviderCreateRejectsEmptyHandlerBeforeTouchingSkeletonFactory)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_NoExceptionsAndErrorReporting",
                "A resolved SomeipdService specifier and an empty AddServiceConfiguration handler",
                "SomeipdServiceProvider::Create is invoked",
                "Creation returns kLogicErrorInvalidServiceConfiguration without touching the skeleton factory");

    StubSomeipdInstanceResolved();
    EXPECT_CALL(GetSkeletonBindingFactoryMock(), Create(_)).Times(0);
    EXPECT_CALL(GetServiceDiscoveryMock(), OfferService(_)).Times(0);

    auto result = SomeipdServiceProvider::Create(std::string{kSomeipdSpecifier},
                                                 SomeipdServiceProvider::AddServiceConfigurationHandler{});

    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), MakeError(MwComBindingError::kLogicErrorInvalidServiceConfiguration));
}

TEST_F(SomeipdServiceBindingTest, ProviderCreateRejectsInvalidInstanceSpecifiers)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_NoExceptionsAndErrorReporting",
                "Empty or malformed SomeipdService instance specifiers",
                "SomeipdServiceProvider::Create is invoked",
                "Creation returns kLogicErrorInvalidInstanceSpecifier without creating a skeleton");

    EXPECT_CALL(GetSkeletonBindingFactoryMock(), Create(_)).Times(0);
    EXPECT_CALL(GetServiceDiscoveryMock(), OfferService(_)).Times(0);

    const auto empty_result = SomeipdServiceProvider::Create("", [](const ServiceConfiguration&) noexcept {
        return true;
    });
    ASSERT_FALSE(empty_result.has_value());
    EXPECT_EQ(empty_result.error(), MakeError(MwComBindingError::kLogicErrorInvalidInstanceSpecifier));

    const auto malformed_result =
        SomeipdServiceProvider::Create(std::string{kInvalidSpecifier}, [](const ServiceConfiguration&) noexcept {
            return true;
        });
    ASSERT_FALSE(malformed_result.has_value());
    EXPECT_EQ(malformed_result.error(), MakeError(MwComBindingError::kLogicErrorInvalidInstanceSpecifier));
}

TEST_F(SomeipdServiceBindingTest, ProviderCreateReturnsCreationFailedWhenInstanceIsUndeployed)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_NoExceptionsAndErrorReporting",
                "A syntactically valid SomeipdService specifier that is not deployed in mw::com",
                "SomeipdServiceProvider::Create is invoked",
                "Creation returns kRuntimeErrorSomeipdServiceCreationFailed");

    EXPECT_CALL(GetSkeletonBindingFactoryMock(), Create(_)).Times(0);
    EXPECT_CALL(GetServiceDiscoveryMock(), OfferService(_)).Times(0);

    const auto undeployed_result =
        SomeipdServiceProvider::Create(std::string{kSomeipdSpecifier}, [](const ServiceConfiguration&) noexcept {
            return true;
        });
    ASSERT_FALSE(undeployed_result.has_value());
    EXPECT_EQ(undeployed_result.error(), MakeError(MwComBindingError::kRuntimeErrorSomeipdServiceCreationFailed));
}

TEST_F(SomeipdServiceBindingTest, ProviderCreateReturnsCreationFailedWhenSkeletonFactoryFails)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_NoExceptionsAndErrorReporting",
                "A deployed SomeipdService specifier whose skeleton factory fails",
                "SomeipdServiceProvider::Create is invoked",
                "Creation returns kRuntimeErrorSomeipdServiceCreationFailed without offering the service");

    StubSomeipdInstanceResolved();
    ExpectSkeletonCreationFailure();
    EXPECT_CALL(GetServiceDiscoveryMock(), OfferService(_)).Times(0);

    const auto factory_failure_result =
        SomeipdServiceProvider::Create(std::string{kSomeipdSpecifier}, [](const ServiceConfiguration&) noexcept {
            return true;
        });
    ASSERT_FALSE(factory_failure_result.has_value());
    EXPECT_EQ(factory_failure_result.error(), MakeError(MwComBindingError::kRuntimeErrorSomeipdServiceCreationFailed));
}

TEST_F(SomeipdServiceBindingTest, ProviderCreateReturnsCreationFailedWhenRegisterHandlerFails)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_NoExceptionsAndErrorReporting",
                "A SomeipdService skeleton whose AddServiceConfiguration RegisterHandler fails",
                "SomeipdServiceProvider::Create is invoked",
                "Creation returns kRuntimeErrorSomeipdServiceCreationFailed without offering or stopping offer");

    StubSomeipdInstanceResolved();
    const auto skel_mocks = ExpectSkeletonWithMethod("AddServiceConfiguration");
    EXPECT_CALL(*skel_mocks.method, RegisterHandler(_))
        .WillOnce(Return(score::MakeUnexpected(score::mw::com::impl::ComErrc::kBindingFailure)));
    EXPECT_CALL(GetServiceDiscoveryMock(), OfferService(_)).Times(0);
    EXPECT_CALL(GetServiceDiscoveryMock(), StopOfferService(_)).Times(0);
    EXPECT_CALL(GetServiceDiscoveryMock(), StopOfferService(_, _)).Times(0);

    const auto result =
        SomeipdServiceProvider::Create(std::string{kSomeipdSpecifier}, [](const ServiceConfiguration&) noexcept {
            return true;
        });

    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), MakeError(MwComBindingError::kRuntimeErrorSomeipdServiceCreationFailed));
}

TEST_F(SomeipdServiceBindingTest, ProviderDestructorDoesNotStopOfferWhenNeverOffered)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_ConnectsServiceConnectors",
                "A created SomeipdServiceProvider that was never offered",
                "The provider is destroyed",
                "StopOfferService and PrepareStopOffer are not invoked");

    StubSomeipdInstanceResolved();
    const auto skel_mocks = ExpectSkeletonWithMethod("AddServiceConfiguration");
    EXPECT_CALL(GetServiceDiscoveryMock(), OfferService(_)).Times(0);
    EXPECT_CALL(GetServiceDiscoveryMock(), StopOfferService(_)).Times(0);
    EXPECT_CALL(GetServiceDiscoveryMock(), StopOfferService(_, _)).Times(0);
    EXPECT_CALL(*skel_mocks.skeleton, PrepareStopOffer(_)).Times(0);

    auto result =
        SomeipdServiceProvider::Create(std::string{kSomeipdSpecifier}, [](const ServiceConfiguration&) noexcept {
            return true;
        });
    ASSERT_TRUE(result.has_value());
    result->reset();
}

TEST_F(SomeipdServiceBindingTest, ProviderOfferReturnsOfferFailedAndSkipsStopOfferWhenPrepareOfferFails)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_NoExceptionsAndErrorReporting",
                "A created SomeipdServiceProvider whose skeleton PrepareOffer fails",
                "Offer is called",
                "Offer returns kRuntimeErrorSomeipdServiceOfferFailed and teardown does not stop offer");

    StubSomeipdInstanceResolved();
    const auto skel_mocks = ExpectSkeletonWithMethod("AddServiceConfiguration");
    EXPECT_CALL(*skel_mocks.skeleton, PrepareOffer(_, _, _))
        .WillOnce(Return(score::MakeUnexpected(score::mw::com::impl::ComErrc::kBindingFailure)));
    EXPECT_CALL(GetServiceDiscoveryMock(), OfferService(_)).Times(0);
    EXPECT_CALL(GetServiceDiscoveryMock(), StopOfferService(_)).Times(0);
    EXPECT_CALL(GetServiceDiscoveryMock(), StopOfferService(_, _)).Times(0);
    EXPECT_CALL(*skel_mocks.skeleton, PrepareStopOffer(_)).Times(0);

    auto provider =
        SomeipdServiceProvider::Create(std::string{kSomeipdSpecifier}, [](const ServiceConfiguration&) noexcept {
            return true;
        });
    ASSERT_TRUE(provider.has_value());

    const auto offer_result = (*provider)->Offer();
    ASSERT_FALSE(offer_result.has_value());
    EXPECT_EQ(offer_result.error(), MakeError(MwComBindingError::kRuntimeErrorSomeipdServiceOfferFailed));
}

TEST_F(SomeipdServiceBindingTest, ProviderOfferReturnsOfferFailedAndSkipsStopOfferWhenServiceDiscoveryFails)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_NoExceptionsAndErrorReporting",
                "A created SomeipdServiceProvider whose ServiceDiscovery OfferService fails",
                "Offer is called",
                "Offer returns kRuntimeErrorSomeipdServiceOfferFailed and teardown skips StopOfferService");

    StubSomeipdInstanceResolved();
    static_cast<void>(ExpectSkeletonWithMethod("AddServiceConfiguration"));
    EXPECT_CALL(GetServiceDiscoveryMock(), OfferService(_))
        .WillOnce(Return(score::MakeUnexpected(score::mw::com::impl::ComErrc::kBindingFailure)));
    EXPECT_CALL(GetServiceDiscoveryMock(), StopOfferService(_)).Times(0);
    EXPECT_CALL(GetServiceDiscoveryMock(), StopOfferService(_, _)).Times(0);

    auto provider =
        SomeipdServiceProvider::Create(std::string{kSomeipdSpecifier}, [](const ServiceConfiguration&) noexcept {
            return true;
        });
    ASSERT_TRUE(provider.has_value());

    const auto offer_result = (*provider)->Offer();
    ASSERT_FALSE(offer_result.has_value());
    EXPECT_EQ(offer_result.error(), MakeError(MwComBindingError::kRuntimeErrorSomeipdServiceOfferFailed));
}

TEST_F(SomeipdServiceBindingTest, ProviderOffersWithdrawsOnDestructionAndForwardsRpcResponses)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_ConnectsServiceConnectors",
                "A created SomeipdServiceProvider with a registered configuration handler",
                "Offer is called, AddServiceConfiguration RPCs arrive, and the provider is destroyed",
                "The configuration bytes and event sizes are forwarded, boolean replies are returned, and offer stops "
                "on destruction");

    StubSomeipdInstanceResolved();
    const auto skel_mocks = ExpectSkeletonWithMethod("AddServiceConfiguration");

    score::mw::com::impl::SkeletonMethodBinding::TypeErasedHandler registered_rpc_handler{};
    EXPECT_CALL(*skel_mocks.method, RegisterHandler(_))
        .WillOnce([&registered_rpc_handler](
                      score::mw::com::impl::SkeletonMethodBinding::TypeErasedHandler&& handler) -> score::Result<void> {
            registered_rpc_handler = std::move(handler);
            return {};
        });
    EXPECT_CALL(GetServiceDiscoveryMock(), OfferService(_)).WillOnce(Return(score::Result<void>{}));
    EXPECT_CALL(GetServiceDiscoveryMock(), StopOfferService(_)).WillOnce(Return(score::Result<void>{}));
    EXPECT_CALL(*skel_mocks.skeleton, PrepareStopOffer(_)).Times(1);

    bool next_handler_reply{true};
    auto received_cfg = std::make_unique<ServiceConfiguration>();
    std::size_t handler_invocations{0U};

    auto provider = SomeipdServiceProvider::Create(
        std::string{kSomeipdSpecifier},
        [&received_cfg, &handler_invocations, &next_handler_reply](const ServiceConfiguration& cfg) noexcept {
            *received_cfg = cfg;
            ++handler_invocations;
            return next_handler_reply;
        });
    ASSERT_TRUE(provider.has_value());
    ASSERT_TRUE((*provider)->Offer().has_value());

    const auto expected_cfg = MakePopulatedConfiguration();
    auto call_buffers = AllocateSomeipdCallBuffers();
    *call_buffers.in_arg = *expected_cfg;

    *call_buffers.return_value = false;
    next_handler_reply = true;
    registered_rpc_handler(
        score::mw::com::impl::QualityType::kASIL_QM, call_buffers.in_arg_bytes, call_buffers.return_bytes);
    EXPECT_EQ(handler_invocations, 1U);
    EXPECT_TRUE(*call_buffers.return_value);
    ASSERT_EQ(received_cfg->gateway_config.size, kGatewayConfigBytes.size());
    for (std::size_t i = 0U; i < kGatewayConfigBytes.size(); ++i)
    {
        SCOPED_TRACE(i);
        EXPECT_EQ(received_cfg->gateway_config.data[i], kGatewayConfigBytes[i]);
    }
    ASSERT_EQ(received_cfg->event_sizes.size, 2U);
    EXPECT_EQ(received_cfg->event_sizes.data[0U], expected_cfg->event_sizes.data[0U]);
    EXPECT_EQ(received_cfg->event_sizes.data[1U], expected_cfg->event_sizes.data[1U]);

    *call_buffers.return_value = true;
    next_handler_reply = false;
    registered_rpc_handler(
        score::mw::com::impl::QualityType::kASIL_QM, call_buffers.in_arg_bytes, call_buffers.return_bytes);
    EXPECT_EQ(handler_invocations, 2U);
    EXPECT_FALSE(*call_buffers.return_value);
}

TEST_F(SomeipdServiceBindingTest, ConsumerCreateRejectsInvalidAndUndeployedSpecifiers)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_NoExceptionsAndErrorReporting",
                "Empty, malformed, or undeployed SomeipdService instance specifiers",
                "SomeipdServiceConsumer::Create is invoked",
                "Creation returns kLogicErrorInvalidInstanceSpecifier without starting discovery");

    const auto cfg = MakePopulatedConfiguration();
    EXPECT_CALL(GetServiceDiscoveryMock(), StartFindService(_, An<score::mw::com::impl::InstanceSpecifier>())).Times(0);

    const auto empty_result = SomeipdServiceConsumer::Create("", *cfg);
    ASSERT_FALSE(empty_result.has_value());
    EXPECT_EQ(empty_result.error(), MakeError(MwComBindingError::kLogicErrorInvalidInstanceSpecifier));

    const auto malformed_result = SomeipdServiceConsumer::Create(std::string{kInvalidSpecifier}, *cfg);
    ASSERT_FALSE(malformed_result.has_value());
    EXPECT_EQ(malformed_result.error(), MakeError(MwComBindingError::kLogicErrorInvalidInstanceSpecifier));

    const auto undeployed_result = SomeipdServiceConsumer::Create(std::string{kSomeipdSpecifier}, *cfg);
    ASSERT_FALSE(undeployed_result.has_value());
    EXPECT_EQ(undeployed_result.error(), MakeError(MwComBindingError::kLogicErrorInvalidInstanceSpecifier));
}

TEST_F(SomeipdServiceBindingTest, ConsumerCreateReturnsFindFailedWhenStartFindServiceFails)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_NoExceptionsAndErrorReporting",
                "A deployed SomeipdService specifier whose StartFindService call fails",
                "SomeipdServiceConsumer::Create is invoked",
                "Creation returns kRuntimeErrorSomeipdServiceFindFailed without calling StopFindService");

    StubSomeipdInstanceResolved();
    const auto cfg = MakePopulatedConfiguration();
    const auto expected_specifier =
        score::mw::com::impl::InstanceSpecifier::Create(std::string{kSomeipdSpecifier}).value();

    EXPECT_CALL(GetServiceDiscoveryMock(),
                StartFindService(_, TypedEq<score::mw::com::impl::InstanceSpecifier>(expected_specifier)))
        .WillOnce(Return(score::MakeUnexpected(score::mw::com::impl::ComErrc::kFindServiceHandlerFailure)));
    EXPECT_CALL(GetServiceDiscoveryMock(), StopFindService(_)).Times(0);

    const auto result = SomeipdServiceConsumer::Create(std::string{kSomeipdSpecifier}, *cfg);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), MakeError(MwComBindingError::kRuntimeErrorSomeipdServiceFindFailed));
}

TEST_F(SomeipdServiceBindingTest, ConsumerConnectsSynchronouslyWhenDiscoveryFiresInsideCreate)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_ConnectsServiceConnectors",
                "A deployed SomeipdService specifier whose discovery fires synchronously inside StartFindService",
                "SomeipdServiceConsumer::Create is invoked",
                "The consumer sends the configuration RPC immediately and reports IsConnected as true");

    StubSomeipdInstanceResolved();
    const auto cfg = MakePopulatedConfiguration();
    const auto handle = MakeSomeipdHandle(kSomeipdSpecifier, kFirstPeerInstanceId);
    const auto find_handle = score::mw::com::impl::make_FindServiceHandle(kFindHandleUid);
    const auto rpc = ExpectSomeipdProxyWithRpc(score::Result<bool>{true});

    EXPECT_CALL(GetServiceDiscoveryMock(), StartFindService(_, An<score::mw::com::impl::InstanceSpecifier>()))
        .WillOnce(
            [&handle, find_handle](score::mw::com::impl::FindServiceHandler<score::mw::com::impl::HandleType> handler,
                                   score::mw::com::impl::InstanceSpecifier) {
                handler({handle}, find_handle);
                return score::Result<score::mw::com::impl::FindServiceHandle>{find_handle};
            });
    EXPECT_CALL(GetServiceDiscoveryMock(), StopFindService(find_handle)).WillOnce(Return(score::Result<void>{}));

    auto consumer = SomeipdServiceConsumer::Create(std::string{kSomeipdSpecifier}, *cfg);
    ASSERT_TRUE(consumer.has_value());
    EXPECT_TRUE((*consumer)->IsConnected());
    EXPECT_TRUE(*rpc.buffers.in_arg == *cfg);
}

TEST_F(SomeipdServiceBindingTest, ConsumerTracksDiscoveryTransitionsIgnoresDuplicateActiveHandleAndReconnects)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_ConnectsServiceConnectors",
                "An active SomeipdServiceConsumer receiving discovery updates across two distinct peer handles",
                "Discovery delivers empty handles, first handle, duplicate handle, replacement handle, loss, and "
                "reappearance",
                "Connectivity tracks peer availability, duplicate active handles are ignored, and distinct handles "
                "replace the proxy");

    StubSomeipdInstanceResolved();
    const auto cfg = MakePopulatedConfiguration();
    const auto h1 = MakeSomeipdHandle(kSomeipdSpecifier, kFirstPeerInstanceId);
    const auto h2 = MakeSomeipdHandle(kSomeipdSpecifier, kSecondPeerInstanceId);
    EXPECT_FALSE(h1 == h2);

    const auto find_handle = score::mw::com::impl::make_FindServiceHandle(kFindHandleUid);
    score::mw::com::impl::FindServiceHandler<score::mw::com::impl::HandleType> find_handler{};

    EXPECT_CALL(GetServiceDiscoveryMock(), StartFindService(_, An<score::mw::com::impl::InstanceSpecifier>()))
        .WillOnce([&find_handler, find_handle](
                      score::mw::com::impl::FindServiceHandler<score::mw::com::impl::HandleType> handler,
                      score::mw::com::impl::InstanceSpecifier) {
            find_handler = std::move(handler);
            return score::Result<score::mw::com::impl::FindServiceHandle>{find_handle};
        });
    EXPECT_CALL(GetServiceDiscoveryMock(), StopFindService(find_handle)).WillOnce(Return(score::Result<void>{}));

    const auto rpc1 = ExpectSomeipdProxyWithRpc(score::Result<bool>{true});
    const auto weak_proxy1 = AttachProxyLifetimeCanary(*rpc1.proxy);
    const auto rpc2 = ExpectSomeipdProxyWithRpc(score::Result<bool>{true});
    const auto weak_proxy2 = AttachProxyLifetimeCanary(*rpc2.proxy);
    const auto rpc3 = ExpectSomeipdProxyWithRpc(score::Result<bool>{true});
    const auto weak_proxy3 = AttachProxyLifetimeCanary(*rpc3.proxy);

    auto consumer = SomeipdServiceConsumer::Create(std::string{kSomeipdSpecifier}, *cfg);
    ASSERT_TRUE(consumer.has_value());
    EXPECT_FALSE((*consumer)->IsConnected());

    // Empty discovery while disconnected stays false without creating any proxy.
    find_handler({}, find_handle);
    EXPECT_FALSE((*consumer)->IsConnected());

    // First handle connects and sends exact ServiceConfiguration.
    find_handler({h1}, find_handle);
    EXPECT_TRUE((*consumer)->IsConnected());
    EXPECT_FALSE(weak_proxy1.expired());
    ASSERT_EQ(rpc1.buffers.in_arg->gateway_config.size, kGatewayConfigBytes.size());
    for (std::size_t i = 0U; i < kGatewayConfigBytes.size(); ++i)
    {
        SCOPED_TRACE(i);
        EXPECT_EQ(rpc1.buffers.in_arg->gateway_config.data[i], kGatewayConfigBytes[i]);
    }
    ASSERT_EQ(rpc1.buffers.in_arg->event_sizes.size, 2U);
    EXPECT_EQ(rpc1.buffers.in_arg->event_sizes.data[0U], cfg->event_sizes.data[0U]);
    EXPECT_EQ(rpc1.buffers.in_arg->event_sizes.data[1U], cfg->event_sizes.data[1U]);

    // Duplicate notification for already-connected h1 keeps proxy1 alive without re-running RPC.
    find_handler({h1}, find_handle);
    EXPECT_TRUE((*consumer)->IsConnected());
    EXPECT_FALSE(weak_proxy1.expired());

    // Distinct handle h2 directly replaces proxy1 and connects proxy2.
    find_handler({h2}, find_handle);
    EXPECT_TRUE((*consumer)->IsConnected());
    EXPECT_TRUE(weak_proxy1.expired());
    EXPECT_FALSE(weak_proxy2.expired());
    EXPECT_TRUE(*rpc2.buffers.in_arg == *cfg);

    // Empty discovery drops connection and destroys active proxy2.
    find_handler({}, find_handle);
    EXPECT_FALSE((*consumer)->IsConnected());
    EXPECT_TRUE(weak_proxy2.expired());

    // Subsequent discovery reconnects cleanly.
    find_handler({h1}, find_handle);
    EXPECT_TRUE((*consumer)->IsConnected());
    EXPECT_FALSE(weak_proxy3.expired());
}

TEST_F(SomeipdServiceBindingTest, ConsumerDoesNotRetainProxyWhenCreateOrRpcFailsAndRetriesSameHandle)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_NoExceptionsAndErrorReporting",
                "A SomeipdServiceConsumer facing proxy creation failure, RPC transport error, peer rejection, and "
                "eventual success",
                "Discovery notifies the same handle repeatedly and teardown encounters a StopFindService error",
                "Failed proxies are destroyed immediately, retries succeed without exceptions, and teardown cleans up");

    StubSomeipdInstanceResolved();
    const auto cfg = MakePopulatedConfiguration();
    const auto h1 = MakeSomeipdHandle(kSomeipdSpecifier, kFirstPeerInstanceId);
    const auto find_handle = score::mw::com::impl::make_FindServiceHandle(kFindHandleUid);
    score::mw::com::impl::FindServiceHandler<score::mw::com::impl::HandleType> find_handler{};

    EXPECT_CALL(GetServiceDiscoveryMock(), StartFindService(_, An<score::mw::com::impl::InstanceSpecifier>()))
        .WillOnce([&find_handler, find_handle](
                      score::mw::com::impl::FindServiceHandler<score::mw::com::impl::HandleType> handler,
                      score::mw::com::impl::InstanceSpecifier) {
            find_handler = std::move(handler);
            return score::Result<score::mw::com::impl::FindServiceHandle>{find_handle};
        });
    EXPECT_CALL(GetServiceDiscoveryMock(), StopFindService(find_handle))
        .WillOnce(Return(score::MakeUnexpected(score::mw::com::impl::ComErrc::kBindingFailure)));

    // Attempt 1: Proxy creation fails -> stays disconnected.
    ExpectProxyCreationFailure();

    // Attempt 2: RPC transport error -> stays disconnected and destroys rejected proxy immediately.
    const auto rpc_transport_err =
        ExpectSomeipdProxyWithRpc(score::MakeUnexpected<bool>(score::mw::com::impl::ComErrc::kBindingFailure));
    const auto weak_transport_err_proxy = AttachProxyLifetimeCanary(*rpc_transport_err.proxy);

    // Attempt 3: Peer rejects configuration (returns false) -> stays disconnected and destroys proxy.
    const auto rpc_rejected = ExpectSomeipdProxyWithRpc(score::Result<bool>{false});
    const auto weak_rejected_proxy = AttachProxyLifetimeCanary(*rpc_rejected.proxy);

    // Attempt 4: Retry with the exact same handle h1 succeeds and retains active proxy until teardown.
    const auto rpc_accepted = ExpectSomeipdProxyWithRpc(score::Result<bool>{true});
    const auto weak_accepted_proxy = AttachProxyLifetimeCanary(*rpc_accepted.proxy);

    auto consumer = SomeipdServiceConsumer::Create(std::string{kSomeipdSpecifier}, *cfg);
    ASSERT_TRUE(consumer.has_value());

    find_handler({h1}, find_handle);
    EXPECT_FALSE((*consumer)->IsConnected());

    find_handler({h1}, find_handle);
    EXPECT_FALSE((*consumer)->IsConnected());
    EXPECT_TRUE(weak_transport_err_proxy.expired());

    find_handler({h1}, find_handle);
    EXPECT_FALSE((*consumer)->IsConnected());
    EXPECT_TRUE(weak_rejected_proxy.expired());

    find_handler({h1}, find_handle);
    EXPECT_TRUE((*consumer)->IsConnected());
    EXPECT_FALSE(weak_accepted_proxy.expired());

    // Destructor cleans up active proxy safely even when StopFindService returns an error.
    consumer->reset();
    EXPECT_TRUE(weak_accepted_proxy.expired());
}

TEST_F(SomeipdServiceBindingTest, ConsumerReleasesInternalLocksAcrossProxyCreateAndAddServiceConfigurationRpc)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_ConnectsServiceConnectors",
                "A SomeipdServiceConsumer whose proxy creation and AddServiceConfiguration RPC trigger concurrent "
                "discovery callbacks",
                "A worker thread invokes the discovery handler while ProxyBindingFactory::Create or DoCall is running",
                "Both concurrent discovery callbacks complete without deadlocking and leave the consumer disconnected");

    StubSomeipdInstanceResolved();
    const auto cfg = MakePopulatedConfiguration();
    const auto h1 = MakeSomeipdHandle(kSomeipdSpecifier, kFirstPeerInstanceId);
    const auto h2 = MakeSomeipdHandle(kSomeipdSpecifier, kSecondPeerInstanceId);
    const auto find_handle = score::mw::com::impl::make_FindServiceHandle(kFindHandleUid);
    score::mw::com::impl::FindServiceHandler<score::mw::com::impl::HandleType> find_handler{};

    // Declare consumer BEFORE ScopedThread workers so workers always join before consumer and
    // find_handler are destroyed (m5).
    std::unique_ptr<SomeipdServiceConsumer> consumer{};
    ScopedThread deferred_create_worker{};
    ScopedThread deferred_rpc_worker{};

    EXPECT_CALL(GetServiceDiscoveryMock(), StartFindService(_, An<score::mw::com::impl::InstanceSpecifier>()))
        .WillOnce([&find_handler, find_handle](
                      score::mw::com::impl::FindServiceHandler<score::mw::com::impl::HandleType> handler,
                      score::mw::com::impl::InstanceSpecifier) {
            find_handler = std::move(handler);
            return score::Result<score::mw::com::impl::FindServiceHandle>{find_handle};
        });
    EXPECT_CALL(GetServiceDiscoveryMock(), StopFindService(find_handle)).WillOnce(Return(score::Result<void>{}));

    // 1) Re-entrant discovery callback during ProxyBindingFactory::Create must not deadlock.
    EXPECT_CALL(GetProxyBindingFactoryMock(), Create(_))
        .InSequence(GetProxyFactorySequence())
        .WillOnce([&find_handler, find_handle, &deferred_create_worker](const score::mw::com::impl::HandleType&) {
            auto done_promise = std::make_shared<std::promise<void>>();
            auto done_future = done_promise->get_future();
            deferred_create_worker = ScopedThread{std::thread{[&find_handler, find_handle, done_promise]() {
                find_handler({}, find_handle);
                done_promise->set_value();
            }}};
            const auto status = done_future.wait_for(kReentrantCallbackTimeout);
            EXPECT_EQ(status, std::future_status::ready);
            if (status == std::future_status::ready)
            {
                deferred_create_worker.Join();
            }
            return std::unique_ptr<score::mw::com::impl::ProxyBinding>{};
        })
        .RetiresOnSaturation();

    // 2) Connect h1 cleanly so consumer holds an active connection before testing RPC lock scope.
    const auto rpc_initial = ExpectSomeipdProxyWithRpc(score::Result<bool>{true});
    static_cast<void>(rpc_initial);

    // 3) Re-entrant discovery callback during AddServiceConfiguration DoCall must not deadlock.
    const auto rpc_reentrant = ExpectSomeipdProxyWithRpc(std::nullopt);
    EXPECT_CALL(*rpc_reentrant.method, DoCall(kExpectedMethodNameIndex))
        .WillOnce([&find_handler, find_handle, &deferred_rpc_worker](std::size_t) {
            auto done_promise = std::make_shared<std::promise<void>>();
            auto done_future = done_promise->get_future();
            deferred_rpc_worker = ScopedThread{std::thread{[&find_handler, find_handle, done_promise]() {
                find_handler({}, find_handle);
                done_promise->set_value();
            }}};
            const auto status = done_future.wait_for(kReentrantCallbackTimeout);
            EXPECT_EQ(status, std::future_status::ready);
            if (status == std::future_status::ready)
            {
                deferred_rpc_worker.Join();
            }
            return score::MakeUnexpected<void>(score::mw::com::impl::ComErrc::kBindingFailure);
        })
        .RetiresOnSaturation();

    auto consumer_result = SomeipdServiceConsumer::Create(std::string{kSomeipdSpecifier}, *cfg);
    ASSERT_TRUE(consumer_result.has_value());
    consumer = std::move(*consumer_result);

    find_handler({h1}, find_handle);
    deferred_create_worker.Join();
    EXPECT_FALSE(consumer->IsConnected());

    find_handler({h1}, find_handle);
    EXPECT_TRUE(consumer->IsConnected());

    find_handler({h2}, find_handle);
    deferred_rpc_worker.Join();
    EXPECT_FALSE(consumer->IsConnected());
}

}  // namespace
}  // namespace score::gateway_ipc_binding::mw_com
