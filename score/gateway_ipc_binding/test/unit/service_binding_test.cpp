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

#include "score/gateway_ipc_binding/impl/service_binding.h"

#include "score/gateway_ipc_binding/error.h"
#include "score/gateway_ipc_binding/gateway_ipc_binding_mw_com.h"
#include "score/gateway_ipc_binding/impl/sample_layout.h"
#include "score/gateway_ipc_binding/test/unit/ipc_binding_test_fixture.h"
#include "score/memory/data_type_size_info.h"
#include "score/mw/com/impl/find_service_handle.h"
#include "score/mw/com/impl/instance_identifier.h"
#include "score/mw/com/impl/instance_specifier.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace score::gateway_ipc_binding::mw_com
{
namespace
{

using ::testing::_;
using ::testing::An;
using ::testing::Return;

constexpr std::size_t kZeroPayloadSize{0U};
constexpr std::size_t kOverMaxPayloadSize{kMaxPayloadLength + 1U};
constexpr std::size_t kZeroSampleCount{0U};
constexpr std::size_t kMinConsumerSampleCount{1U};
constexpr std::size_t kMaxValidSampleCount{kNumberOfSampleSlots};
constexpr std::size_t kOverMaxSampleCount{kNumberOfSampleSlots + 1U};
constexpr std::size_t kExpectedEvent0SampleSize{24U};
constexpr std::size_t kExpectedValidConfigCaseCount{5U};
constexpr std::size_t kExpectedInvalidConfigCaseCount{14U};
constexpr std::size_t kSingleResolvedInstanceCount{1U};
constexpr std::size_t kTwoDeployedEvents{2U};
constexpr std::uint32_t kExpectedShmMajorVersion{1U};
constexpr std::uint32_t kExpectedShmMinorVersion{0U};
constexpr std::uint8_t kExpectedShmMaxSubscribers{1U};
constexpr std::uint16_t kCustomInstanceId{0xFFFFU};
constexpr std::uint16_t kFirstArbitraryEventId{0x1234U};
constexpr std::uint16_t kSecondArbitraryEventId{0x5678U};
constexpr std::uint32_t kDummyFindHandleUid{7U};

struct ServiceConfigCase
{
    std::string_view description;
    ServiceConfig config;
};

ServiceConfig MakeCustomConfig(const std::string_view specifier,
                               const Role role,
                               std::vector<EventConfig> events,
                               const std::size_t max_sample_count,
                               const std::uint16_t service_id = kDefaultServiceId,
                               const std::uint16_t instance_id = kDefaultInstanceId)
{
    auto cfg = MakeMultiEventServiceConfig(role, std::move(events), specifier, service_id, max_sample_count);
    cfg.instance_id = instance_id;
    return cfg;
}

ServiceConfig MakeSingleEventConfig(const std::string_view specifier,
                                    const Role role,
                                    const std::size_t max_sample_count,
                                    const std::size_t max_payload_size = kEvent0MaxPayload,
                                    const std::uint16_t service_id = kDefaultServiceId,
                                    const std::uint16_t instance_id = kDefaultInstanceId)
{
    return MakeCustomConfig(specifier,
                            role,
                            {EventConfig{std::string{kEvent0}, MwComEventId{kEvent0Id}, max_payload_size}},
                            max_sample_count,
                            service_id,
                            instance_id);
}

ServiceConfig MakeTwoEventConsumerConfig(EventConfig first_event, EventConfig second_event)
{
    return MakeCustomConfig(kValidBridgedSpecifier,
                            Role::kConsumer,
                            {std::move(first_event), std::move(second_event)},
                            kMinConsumerSampleCount);
}

void AssertLolaShmTwoEventDeployment(const score::mw::com::impl::InstanceIdentifier& resolved_id,
                                     const std::string& expected_specifier,
                                     const std::uint16_t expected_service_id,
                                     const std::uint16_t expected_instance_id)
{
    const score::mw::com::impl::InstanceIdentifierView view{resolved_id};
    const auto& instance_dep = view.GetServiceInstanceDeployment();
    EXPECT_EQ(instance_dep.asilLevel_, score::mw::com::impl::QualityType::kASIL_QM);
    EXPECT_EQ(instance_dep.instance_specifier_.ToString(), expected_specifier);
    EXPECT_EQ(instance_dep.service_,
              score::mw::com::impl::make_ServiceIdentifierType(
                  expected_specifier, kExpectedShmMajorVersion, kExpectedShmMinorVersion));

    const auto* const lola_inst_dep =
        std::get_if<score::mw::com::impl::LolaServiceInstanceDeployment>(&instance_dep.bindingInfo_);
    ASSERT_NE(lola_inst_dep, nullptr);
    ASSERT_TRUE(lola_inst_dep->instance_id_.has_value());
    EXPECT_EQ(lola_inst_dep->instance_id_->GetId(), expected_instance_id);
    ASSERT_EQ(lola_inst_dep->events_.size(), kTwoDeployedEvents);
    ASSERT_NE(lola_inst_dep->events_.find(std::string{kEvent0}), lola_inst_dep->events_.end());
    ASSERT_NE(lola_inst_dep->events_.find(std::string{kEvent1}), lola_inst_dep->events_.end());
    EXPECT_EQ(lola_inst_dep->events_.at(std::string{kEvent0}).GetNumberOfSampleSlots(), kNumberOfSampleSlots);
    EXPECT_EQ(lola_inst_dep->events_.at(std::string{kEvent0}).max_subscribers_, kExpectedShmMaxSubscribers);
    EXPECT_EQ(lola_inst_dep->events_.at(std::string{kEvent1}).GetNumberOfSampleSlots(), kNumberOfSampleSlots);
    EXPECT_EQ(lola_inst_dep->events_.at(std::string{kEvent1}).max_subscribers_, kExpectedShmMaxSubscribers);

    const auto& type_dep = view.GetServiceTypeDeployment();
    const auto* const lola_type_dep =
        std::get_if<score::mw::com::impl::LolaServiceTypeDeployment>(&type_dep.binding_info_);
    ASSERT_NE(lola_type_dep, nullptr);
    EXPECT_EQ(lola_type_dep->service_id_, expected_service_id);
    ASSERT_EQ(lola_type_dep->events_.size(), kTwoDeployedEvents);
    EXPECT_EQ(lola_type_dep->events_.at(std::string{kEvent0}), kFirstArbitraryEventId);
    EXPECT_EQ(lola_type_dep->events_.at(std::string{kEvent1}), kSecondArbitraryEventId);
}

using ServiceBindingTest = IpcBindingTestFixture;

TEST_F(ServiceBindingTest, AcceptsValidServiceConfigBoundaries)
{
    const std::vector<ServiceConfigCase> valid_cases{
        {
            "consumer_min_sample_count_and_zero_payload",
            MakeSingleEventConfig(kValidBridgedSpecifier, Role::kConsumer, kMinConsumerSampleCount, kZeroPayloadSize),
        },
        {
            "consumer_max_sample_count_and_max_payload_length",
            MakeSingleEventConfig(kValidBridgedSpecifier, Role::kConsumer, kMaxValidSampleCount, kMaxPayloadLength),
        },
        {
            "provider_zero_sample_count_allowed",
            MakeSingleEventConfig(kValidBridgedSpecifier, Role::kProvider, kZeroSampleCount),
        },
        {
            "provider_max_sample_count_and_multiple_distinct_events",
            MakeCustomConfig("bridged_x",
                             Role::kProvider,
                             {
                                 EventConfig{std::string{kEvent0}, MwComEventId{kEvent0Id}, kZeroPayloadSize},
                                 EventConfig{std::string{kEvent1}, MwComEventId{kEvent1Id}, kMaxPayloadLength},
                             },
                             kMaxValidSampleCount),
        },
        {
            "exact_eight_byte_bridged_prefix_passes_validation",
            MakeSingleEventConfig("bridged_", Role::kConsumer, kMinConsumerSampleCount),
        },
    };

    ASSERT_EQ(valid_cases.size(), kExpectedValidConfigCaseCount);
    for (const auto& test_case : valid_cases)
    {
        SCOPED_TRACE(test_case.description);
        const auto result = Validate(test_case.config);
        EXPECT_TRUE(result.has_value());
    }
}

TEST_F(ServiceBindingTest, RejectsInvalidServiceConfigBoundaries)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_NoExceptionsAndErrorReporting",
                "bridged ServiceConfig instances violating prefix, event, payload size, or sample-count invariants",
                "Validate is called for each invalid configuration",
                "Validate returns MwComBindingError::kLogicErrorInvalidServiceConfiguration via score::Result");

    const EventConfig valid_ev0{std::string{kEvent0}, MwComEventId{kEvent0Id}, kEvent0MaxPayload};
    const std::vector<ServiceConfigCase> invalid_cases{
        {"empty_instance_specifier", MakeSingleEventConfig("", Role::kConsumer, kMinConsumerSampleCount)},
        {"truncated_seven_byte_bridged_prefix",
         MakeSingleEventConfig("bridged", Role::kConsumer, kMinConsumerSampleCount)},
        {"eight_byte_char_mismatch_bridge_prefix",
         MakeSingleEventConfig("bridge_x", Role::kConsumer, kMinConsumerSampleCount)},
        {"case_mismatched_bridged_prefix",
         MakeSingleEventConfig("Bridged_x", Role::kConsumer, kMinConsumerSampleCount)},
        {"non_zero_offset_before_bridged_prefix",
         MakeSingleEventConfig("_bridged_x", Role::kConsumer, kMinConsumerSampleCount)},
        {"empty_events_vector", MakeCustomConfig(kValidBridgedSpecifier, Role::kConsumer, {}, kMinConsumerSampleCount)},
        {"empty_event_name_on_second_event",
         MakeTwoEventConsumerConfig(valid_ev0, EventConfig{"", MwComEventId{kEvent1Id}, kEvent1MaxPayload})},
        {"duplicate_event_name_with_distinct_ids",
         MakeTwoEventConsumerConfig(valid_ev0,
                                    EventConfig{std::string{kEvent0}, MwComEventId{kEvent1Id}, kEvent1MaxPayload})},
        {"duplicate_event_id_with_distinct_names",
         MakeTwoEventConsumerConfig(valid_ev0,
                                    EventConfig{std::string{kEvent1}, MwComEventId{kEvent0Id}, kEvent1MaxPayload})},
        {"payload_size_one_above_uint32_max",
         MakeTwoEventConsumerConfig(valid_ev0,
                                    EventConfig{std::string{kEvent1}, MwComEventId{kEvent1Id}, kOverMaxPayloadSize})},
        {"payload_size_at_size_max",
         MakeSingleEventConfig(
             kValidBridgedSpecifier, Role::kProvider, kZeroSampleCount, std::numeric_limits<std::size_t>::max())},
        {"consumer_zero_sample_count_rejected",
         MakeSingleEventConfig(kValidBridgedSpecifier, Role::kConsumer, kZeroSampleCount)},
        {"consumer_sample_count_above_slot_limit",
         MakeSingleEventConfig(kValidBridgedSpecifier, Role::kConsumer, kOverMaxSampleCount)},
        {"provider_sample_count_above_slot_limit",
         MakeSingleEventConfig(kValidBridgedSpecifier, Role::kProvider, kOverMaxSampleCount)},
    };

    ASSERT_EQ(invalid_cases.size(), kExpectedInvalidConfigCaseCount);
    const auto expected_error = MakeError(MwComBindingError::kLogicErrorInvalidServiceConfiguration);
    for (const auto& test_case : invalid_cases)
    {
        SCOPED_TRACE(test_case.description);
        const auto result = Validate(test_case.config);
        ASSERT_FALSE(result.has_value());
        EXPECT_EQ(result.error(), expected_error);
    }
}

TEST_F(ServiceBindingTest, ParsesAndVerifiesDeployedInstanceSpecifiers)
{
    StubInstanceNotResolved(kSecondBridgedSpecifier);

    const auto valid_spec = MakeInstanceSpecifier(std::string{kValidBridgedSpecifier});
    ASSERT_TRUE(valid_spec.has_value());
    EXPECT_EQ(*valid_spec, score::mw::com::InstanceSpecifier::Create(std::string{kValidBridgedSpecifier}).value());

    const auto expected_spec_error = MakeError(MwComBindingError::kLogicErrorInvalidInstanceSpecifier);

    const auto empty_spec = MakeInstanceSpecifier("");
    ASSERT_FALSE(empty_spec.has_value());
    EXPECT_EQ(empty_spec.error(), expected_spec_error);

    const auto malformed_spec = MakeInstanceSpecifier(std::string{kInvalidBridgedSpecifier});
    ASSERT_FALSE(malformed_spec.has_value());
    EXPECT_EQ(malformed_spec.error(), expected_spec_error);

    EXPECT_TRUE(CheckInstanceIsDeployed(*valid_spec, std::string{kValidBridgedSpecifier}).has_value());

    const auto undeployed_spec = MakeInstanceSpecifier(std::string{kSecondBridgedSpecifier});
    ASSERT_TRUE(undeployed_spec.has_value());
    const auto undeployed_check = CheckInstanceIsDeployed(*undeployed_spec, std::string{kSecondBridgedSpecifier});
    ASSERT_FALSE(undeployed_check.has_value());
    EXPECT_EQ(undeployed_check.error(), expected_spec_error);
}

TEST_F(ServiceBindingTest, AddsUndeployedServicesToRuntimeAndSkipsDeployedOnes)
{
    EXPECT_TRUE(AddToMwComRuntime({}).has_value());

    const auto first_ids = NextUniqueBridgedIds("runtime_first");
    const auto second_ids = NextUniqueBridgedIds("runtime_second");
    ASSERT_TRUE(ResolveInRealRuntime(first_ids.specifier).empty());
    ASSERT_TRUE(ResolveInRealRuntime(second_ids.specifier).empty());

    const auto first_cfg = MakeCustomConfig(
        first_ids.specifier,
        Role::kConsumer,
        {
            EventConfig{std::string{kEvent0}, MwComEventId{kFirstArbitraryEventId}, kEvent0MaxPayload},
            EventConfig{std::string{kEvent1}, MwComEventId{kSecondArbitraryEventId}, kEvent1MaxPayload},
        },
        kDefaultMaxSampleCount,
        first_ids.service_id,
        kCustomInstanceId);
    const auto second_cfg =
        MakeCustomConfig(second_ids.specifier,
                         Role::kProvider,
                         {EventConfig{std::string{kEvent2}, MwComEventId{kEvent2Id}, kEvent2MaxPayload}},
                         kZeroSampleCount,
                         second_ids.service_id,
                         kDefaultInstanceId);

    ASSERT_TRUE(AddToMwComRuntime({first_cfg, second_cfg}).has_value());

    const auto first_resolved = ResolveInRealRuntime(first_ids.specifier);
    ASSERT_EQ(first_resolved.size(), kSingleResolvedInstanceCount);
    ASSERT_NO_FATAL_FAILURE(AssertLolaShmTwoEventDeployment(
        first_resolved.front(), first_ids.specifier, first_ids.service_id, kCustomInstanceId));

    ASSERT_EQ(ResolveInRealRuntime(second_ids.specifier).size(), kSingleResolvedInstanceCount);

    const auto first_spec = MakeInstanceSpecifier(first_ids.specifier);
    ASSERT_TRUE(first_spec.has_value());
    EXPECT_TRUE(CheckInstanceIsDeployed(*first_spec, first_ids.specifier).has_value());

    // Idempotent repeat call + mix of already-deployed and newly undeployed services skips
    // already-deployed services without calling AddConfiguration twice for them.
    const auto third_ids = NextUniqueBridgedIds("runtime_third");
    ASSERT_TRUE(ResolveInRealRuntime(third_ids.specifier).empty());
    const auto third_cfg = MakeSingleEventConfig(
        third_ids.specifier, Role::kConsumer, kDefaultMaxSampleCount, kEvent0MaxPayload, third_ids.service_id);
    const auto pre_stubbed_cfg = MakeServiceConfig(Role::kConsumer, kValidBridgedSpecifier);

    ASSERT_TRUE(AddToMwComRuntime({pre_stubbed_cfg, first_cfg, second_cfg, third_cfg}).has_value());
    EXPECT_EQ(ResolveInRealRuntime(third_ids.specifier).size(), kSingleResolvedInstanceCount);
}

TEST_F(ServiceBindingTest, RejectsInvalidOrDuplicateBatchWithoutMutatingRuntime)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_NoExceptionsAndErrorReporting",
                "service batches containing duplicate specifiers, duplicate service IDs, or invalid entries",
                "AddToMwComRuntime is called with each invalid batch",
                "AddToMwComRuntime returns the specific configuration or specifier error without mutating the runtime");

    const auto invalid_cfg_error = MakeError(MwComBindingError::kLogicErrorInvalidServiceConfiguration);
    const auto invalid_spec_error = MakeError(MwComBindingError::kLogicErrorInvalidInstanceSpecifier);

    const auto shared_ids = NextUniqueBridgedIds("dup_spec");
    const auto dup_spec_res = AddToMwComRuntime({
        MakeSingleEventConfig(
            shared_ids.specifier, Role::kConsumer, kDefaultMaxSampleCount, kEvent0MaxPayload, shared_ids.service_id),
        MakeSingleEventConfig(shared_ids.specifier,
                              Role::kProvider,
                              kZeroSampleCount,
                              kEvent0MaxPayload,
                              NextUniqueBridgedIds("dup_spec_b").service_id),
    });
    ASSERT_FALSE(dup_spec_res.has_value());
    EXPECT_EQ(dup_spec_res.error(), invalid_cfg_error);
    EXPECT_TRUE(ResolveInRealRuntime(shared_ids.specifier).empty());

    const auto ids_a = NextUniqueBridgedIds("dup_id_a");
    const auto ids_b = NextUniqueBridgedIds("dup_id_b");
    const auto dup_id_res = AddToMwComRuntime({
        MakeSingleEventConfig(
            ids_a.specifier, Role::kConsumer, kDefaultMaxSampleCount, kEvent0MaxPayload, ids_a.service_id),
        MakeSingleEventConfig(ids_b.specifier, Role::kProvider, kZeroSampleCount, kEvent0MaxPayload, ids_a.service_id),
    });
    ASSERT_FALSE(dup_id_res.has_value());
    EXPECT_EQ(dup_id_res.error(), invalid_cfg_error);
    EXPECT_TRUE(ResolveInRealRuntime(ids_a.specifier).empty());
    EXPECT_TRUE(ResolveInRealRuntime(ids_b.specifier).empty());

    const auto valid_before_bad_cfg = NextUniqueBridgedIds("valid_before_invalid_cfg");
    const auto bad_cfg_res = AddToMwComRuntime({
        MakeSingleEventConfig(valid_before_bad_cfg.specifier,
                              Role::kConsumer,
                              kDefaultMaxSampleCount,
                              kEvent0MaxPayload,
                              valid_before_bad_cfg.service_id),
        MakeSingleEventConfig("unprefixed/spec",
                              Role::kConsumer,
                              kDefaultMaxSampleCount,
                              kEvent0MaxPayload,
                              NextUniqueBridgedIds("bad_cfg").service_id),
    });
    ASSERT_FALSE(bad_cfg_res.has_value());
    EXPECT_EQ(bad_cfg_res.error(), invalid_cfg_error);
    EXPECT_TRUE(ResolveInRealRuntime(valid_before_bad_cfg.specifier).empty());

    const auto valid_before_bad_spec = NextUniqueBridgedIds("valid_before_bad_spec");
    const auto bad_spec_res = AddToMwComRuntime({
        MakeSingleEventConfig(valid_before_bad_spec.specifier,
                              Role::kConsumer,
                              kDefaultMaxSampleCount,
                              kEvent0MaxPayload,
                              valid_before_bad_spec.service_id),
        MakeSingleEventConfig(kInvalidBridgedSpecifier,
                              Role::kConsumer,
                              kDefaultMaxSampleCount,
                              kEvent0MaxPayload,
                              NextUniqueBridgedIds("malformed_spec").service_id),
    });
    ASSERT_FALSE(bad_spec_res.has_value());
    EXPECT_EQ(bad_spec_res.error(), invalid_spec_error);
    EXPECT_TRUE(ResolveInRealRuntime(valid_before_bad_spec.specifier).empty());
}

TEST_F(ServiceBindingTest, RejectsInvalidOrUndeployedConfigInMakeServiceBinding)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_NoExceptionsAndErrorReporting",
                "invalid, undeployed, or failing-setup service configurations",
                "MakeServiceBinding is invoked for consumer and provider roles",
                "MakeServiceBinding returns the exact MwComBindingError via score::Result without starting discovery");

    EXPECT_CALL(GetServiceDiscoveryMock(), StartFindService(_, An<score::mw::com::impl::InstanceSpecifier>())).Times(0);
    StubInstanceNotResolved(kSecondBridgedSpecifier);
    ExpectServerConnectorCreationFailure();
    ExpectSkeletonCreationFailure();

    const auto invalid_cfg = MakeServiceConfig(Role::kConsumer, "missing_prefix/service");
    const auto invalid_res = MakeServiceBinding(socom_runtime_, invalid_cfg, GetReconcileExecutor());
    ASSERT_FALSE(invalid_res.has_value());
    EXPECT_EQ(invalid_res.error(), MakeError(MwComBindingError::kLogicErrorInvalidServiceConfiguration));

    auto undeployed_cfg = MakeServiceConfig(Role::kConsumer, kSecondBridgedSpecifier);
    undeployed_cfg.service_id = kSecondServiceId;
    const auto undeployed_res = MakeServiceBinding(socom_runtime_, undeployed_cfg, GetReconcileExecutor());
    ASSERT_FALSE(undeployed_res.has_value());
    EXPECT_EQ(undeployed_res.error(), MakeError(MwComBindingError::kLogicErrorInvalidInstanceSpecifier));

    const auto setup_fail_res =
        MakeServiceBinding(socom_runtime_, MakeServiceConfig(Role::kConsumer), GetReconcileExecutor());
    ASSERT_FALSE(setup_fail_res.has_value());
    EXPECT_EQ(setup_fail_res.error(), MakeError(MwComBindingError::kRuntimeErrorServiceSetupFailed));

    const auto provider_fail_res =
        MakeServiceBinding(socom_runtime_, MakeServiceConfig(Role::kProvider), GetReconcileExecutor());
    ASSERT_FALSE(provider_fail_res.has_value());
    EXPECT_EQ(provider_fail_res.error(), MakeError(MwComBindingError::kRuntimeErrorServiceSetupFailed));
}

TEST_F(ServiceBindingTest, CreatesConsumerServiceBindingAndDefersDiscoveryUntilStart)
{
    auto* const server_connector = ExpectServerConnectorCreated();
    EXPECT_CALL(*server_connector, Enable()).Times(0);

    const auto expected_specifier =
        score::mw::com::impl::InstanceSpecifier::Create(std::string{kValidBridgedSpecifier}).value();
    const auto expected_find_handle = score::mw::com::impl::make_FindServiceHandle(kDummyFindHandleUid);

    std::size_t start_find_calls{0U};
    EXPECT_CALL(GetServiceDiscoveryMock(), StartFindService(_, expected_specifier))
        .WillOnce([&start_find_calls, expected_find_handle](auto, auto) {
            ++start_find_calls;
            return score::Result<score::mw::com::impl::FindServiceHandle>{expected_find_handle};
        });
    EXPECT_CALL(GetServiceDiscoveryMock(), StopFindService(expected_find_handle))
        .WillOnce(Return(score::Result<void>{}));

    auto consumer_res = MakeServiceBinding(socom_runtime_, MakeServiceConfig(Role::kConsumer), GetReconcileExecutor());
    ASSERT_TRUE(consumer_res.has_value());
    ASSERT_NE(*consumer_res, nullptr);
    EXPECT_EQ(start_find_calls, 0U);

    EXPECT_TRUE((*consumer_res)->Start().has_value());
    EXPECT_EQ(start_find_calls, 1U);
}

TEST_F(ServiceBindingTest, CreatesProviderServiceBindingWithNoOpStart)
{
    const auto skel_mocks = ExpectSkeletonWithEvent(kEvent0);
    ON_CALL(*skel_mocks.event, GetEventDataTypeSizeInfo())
        .WillByDefault(Return(score::memory::DataTypeSizeInfo{kExpectedEvent0SampleSize, kSampleAlignment}));
    static_cast<void>(ExpectClientConnectorCreated());
    EXPECT_CALL(GetServiceDiscoveryMock(), OfferService(_)).Times(0);
    EXPECT_CALL(GetServiceDiscoveryMock(), StartFindService(_, An<score::mw::com::impl::InstanceSpecifier>())).Times(0);

    auto provider_cfg = MakeServiceConfig(Role::kProvider);
    provider_cfg.max_sample_count = kZeroSampleCount;
    auto provider_res = MakeServiceBinding(socom_runtime_, provider_cfg, GetReconcileExecutor());
    ASSERT_TRUE(provider_res.has_value());
    ASSERT_NE(*provider_res, nullptr);
    EXPECT_TRUE((*provider_res)->Start().has_value());
}

}  // namespace
}  // namespace score::gateway_ipc_binding::mw_com
