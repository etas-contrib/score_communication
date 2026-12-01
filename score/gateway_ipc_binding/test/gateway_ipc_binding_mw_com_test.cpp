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

#include "score/gateway_ipc_binding/gateway_ipc_binding_mw_com.h"

#include "score/gateway_ipc_binding/impl/someipd_service.h"
#include "score/gateway_ipc_binding/test/util.h"
#include "score/mw/com/runtime.h"
#include "score/socom/runtime.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace score::gateway_ipc_binding::mw_com
{
namespace
{

/// \brief Instance specifier used by most tests, present in the test mw_com_config.json
constexpr const char* kSomeipdSpecifier = "someipd/daemon";
/// \brief Second instance specifier, so that tests needing an isolated pair do not interfere
constexpr const char* kSomeipdSpecifierSecondPair = "someipd/daemon_second_pair";

/// \brief mw::com service discovery is asynchronous, so state changes have to be awaited
constexpr std::chrono::seconds kDiscoveryTimeout{10};
constexpr std::chrono::milliseconds kPollInterval{5};

/// \brief Wait until the client reports the expected connection state
/// \return The observed state, so that the caller can assert on it with a useful message
bool WaitForConnected(const GatewayIpcBindingClient& client, const bool expected)
{
    const auto deadline = std::chrono::steady_clock::now() + kDiscoveryTimeout;
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (client.IsConnected() == expected)
        {
            return expected;
        }
        std::this_thread::sleep_for(kPollInterval);
    }
    return client.IsConnected();
}

/// \brief someipd handler that accepts every gatewayd and sets up no bridged service
bool AcceptWithoutServices(score::cpp::span<const std::byte>, const AddBridgedServices&)
{
    return true;
}

class GatewayIpcBindingMwComComponentTest : public ::testing::Test
{
  protected:
    socom::Runtime::Uptr client_runtime_ = score::socom::CreateRuntime();
    socom::Runtime::Uptr server_runtime_ = score::socom::CreateRuntime();
};

TEST_F(GatewayIpcBindingMwComComponentTest, SampleSizeIsPrefixPlusPayload)
{
    const EventConfig event{"an_event", MwComEventId{1U}, 1024U};

    EXPECT_EQ(SampleSize(event), kSamplePrefixSize + 1024U);
}

TEST_F(GatewayIpcBindingMwComComponentTest, SampleSizeOfAnEmptyEventIsThePrefix)
{
    const EventConfig event{"an_event", MwComEventId{1U}, 0U};

    EXPECT_EQ(SampleSize(event), kSamplePrefixSize);
}

TEST_F(GatewayIpcBindingMwComComponentTest, SampleSizeIsAMultipleOfTheSampleAlignment)
{
    // A mw::com DataTypeMetaInfo::size must be an integer multiple of its alignment, so an odd
    // payload size is rounded up rather than rejected.
    const EventConfig event{"an_event", MwComEventId{1U}, 1U};

    EXPECT_EQ(SampleSize(event) % kSampleAlignment, 0U);
    EXPECT_EQ(SampleSize(event), kSamplePrefixSize + kSampleAlignment);
}

TEST_F(GatewayIpcBindingMwComComponentTest, CreateServerSucceeds)
{
    const auto server = CreateServer(*server_runtime_, kSomeipdSpecifierSecondPair, AcceptWithoutServices);

    EXPECT_NE(server, nullptr);
}

TEST_F(GatewayIpcBindingMwComComponentTest, CreateServerWithoutInstanceSpecifierFails)
{
    const auto server = CreateServer(*server_runtime_, "", AcceptWithoutServices);

    EXPECT_EQ(server, nullptr);
}

TEST_F(GatewayIpcBindingMwComComponentTest, CreateClientSucceedsBeforeTheServerExists)
{
    const auto client = CreateClient(*client_runtime_, kSomeipdSpecifierSecondPair);

    ASSERT_NE(client, nullptr);
    // Nothing offers the instance, so the peer must not be reported as connected.
    EXPECT_FALSE(client->IsConnected());
}

TEST_F(GatewayIpcBindingMwComComponentTest, CreateClientWithInvalidInstanceSpecifierFails)
{
    // A specifier that is not in mw_com_config.json cannot be resolved.
    const auto client = CreateClient(*client_runtime_, "no/such/instance");

    EXPECT_EQ(client, nullptr);
}

TEST_F(GatewayIpcBindingMwComComponentTest, StartOnAnUnconfiguredInstanceSpecifierFails)
{
    // CreateServer() only checks that a specifier was given; a specifier that mw::com cannot
    // resolve is reported by Start().
    const auto server = CreateServer(*server_runtime_, "no/such/instance", AcceptWithoutServices);
    ASSERT_NE(server, nullptr);

    EXPECT_FALSE(server->Start().has_value());
}

TEST_F(GatewayIpcBindingMwComComponentTest, StartingTheServerTwiceFails)
{
    const auto server = CreateServer(*server_runtime_, kSomeipdSpecifierSecondPair, AcceptWithoutServices);
    ASSERT_NE(server, nullptr);
    ASSERT_TRUE(server->Start().has_value());

    EXPECT_FALSE(server->Start().has_value());
}

TEST_F(GatewayIpcBindingMwComComponentTest, ClientReportsConnectedOnceTheServerIsStarted)
{
    const auto server = CreateServer(*server_runtime_, kSomeipdSpecifier, AcceptWithoutServices);
    ASSERT_NE(server, nullptr);

    const auto client = CreateClient(*client_runtime_, kSomeipdSpecifier, {}, "test_client");
    ASSERT_NE(client, nullptr);
    EXPECT_FALSE(client->IsConnected());

    ASSERT_TRUE(server->Start().has_value());

    EXPECT_TRUE(WaitForConnected(*client, true));
}

TEST_F(GatewayIpcBindingMwComComponentTest, ClientReportsConnectedWhenTheServerStartedFirst)
{
    const auto server = CreateServer(*server_runtime_, kSomeipdSpecifier, AcceptWithoutServices);
    ASSERT_NE(server, nullptr);
    ASSERT_TRUE(server->Start().has_value());

    const auto client = CreateClient(*client_runtime_, kSomeipdSpecifier);
    ASSERT_NE(client, nullptr);

    EXPECT_TRUE(WaitForConnected(*client, true));
}

TEST_F(GatewayIpcBindingMwComComponentTest, ClientReportsDisconnectedWhenTheServerGoesAway)
{
    auto server = CreateServer(*server_runtime_, kSomeipdSpecifier, AcceptWithoutServices);
    ASSERT_NE(server, nullptr);
    ASSERT_TRUE(server->Start().has_value());

    const auto client = CreateClient(*client_runtime_, kSomeipdSpecifier);
    ASSERT_NE(client, nullptr);
    ASSERT_TRUE(WaitForConnected(*client, true));

    server.reset();

    EXPECT_FALSE(WaitForConnected(*client, false));
}

TEST_F(GatewayIpcBindingMwComComponentTest, ClientReconnectsWhenTheServerComesBack)
{
    const auto client = CreateClient(*client_runtime_, kSomeipdSpecifier);
    ASSERT_NE(client, nullptr);

    {
        const auto server = CreateServer(*server_runtime_, kSomeipdSpecifier, AcceptWithoutServices);
        ASSERT_NE(server, nullptr);
        ASSERT_TRUE(server->Start().has_value());
        ASSERT_TRUE(WaitForConnected(*client, true));
    }
    ASSERT_FALSE(WaitForConnected(*client, false));

    const auto restarted_server = CreateServer(*server_runtime_, kSomeipdSpecifier, AcceptWithoutServices);
    ASSERT_NE(restarted_server, nullptr);
    ASSERT_TRUE(restarted_server->Start().has_value());

    EXPECT_TRUE(WaitForConnected(*client, true));
}

/// \brief One bridged service configuration, by default a valid one
/// \details Individual tests spoil exactly one aspect of it, so that what is under test is
///          obvious from the call site.
///          Default service_id 6401U matches "bridged_ipc/bridged" in mw_com_config.json. Tests
///          that dynamically add new services to the process-wide mw::com runtime pass distinct
///          service IDs (0x7001U..0x7006U).
ServiceConfigs BridgedServices(std::string instance_specifier,
                               const Role role,
                               std::vector<EventConfig> events = {EventConfig{"event_a", MwComEventId{1U}, 128U}},
                               const std::size_t max_sample_count = 4U,
                               const std::uint16_t service_id = 6401U)
{
    return ServiceConfigs{ServiceConfig{
        socom::ServiceInterfaceIdentifier{std::string_view{"bridged_/test/ipc/BridgedService"},
                                          socom::ServiceInterfaceIdentifier::Version{1U, 0U}},
        socom::ServiceInstance{std::string_view{"1"}},
        std::move(instance_specifier),
        service_id,
        1U,
        role,
        std::move(events),
        max_sample_count,
    }};
}

/// \brief True if the mw::com runtime knows the instance specifier
bool IsDeployed(const std::string& instance_specifier)
{
    auto specifier = score::mw::com::InstanceSpecifier::Create(std::string{instance_specifier});
    const auto identifiers = score::mw::com::runtime::ResolveInstanceIDs(specifier.value());
    return identifiers.has_value() && !identifiers.value().empty();
}

TEST_F(GatewayIpcBindingMwComComponentTest, TheServerAddsTheBridgedServicesOfACallToMwCom)
{
    ASSERT_FALSE(IsDeployed("bridged_ipc/added_by_the_server"));
    const auto server =
        CreateServer(*server_runtime_,
                     kSomeipdSpecifierSecondPair,
                     [](score::cpp::span<const std::byte>, const AddBridgedServices& add_bridged_services) {
                         return add_bridged_services(BridgedServices("bridged_ipc/added_by_the_server",
                                                                     Role::kConsumer,
                                                                     {EventConfig{"event_a", MwComEventId{1U}, 128U}},
                                                                     4U,
                                                                     0x7001U));
                     });
    ASSERT_NE(server, nullptr);
    ASSERT_TRUE(server->Start().has_value());

    const auto client = CreateClient(*client_runtime_, kSomeipdSpecifierSecondPair);
    ASSERT_NE(client, nullptr);

    EXPECT_TRUE(WaitForConnected(*client, true));
    EXPECT_TRUE(IsDeployed("bridged_ipc/added_by_the_server"));
}

TEST_F(GatewayIpcBindingMwComComponentTest, CreateClientAddsItsBridgedServicesToMwCom)
{
    ASSERT_FALSE(IsDeployed("bridged_ipc/added_by_the_client"));

    const auto client = CreateClient(*client_runtime_,
                                     kSomeipdSpecifierSecondPair,
                                     BridgedServices("bridged_ipc/added_by_the_client",
                                                     Role::kConsumer,
                                                     {EventConfig{"event_a", MwComEventId{1U}, 128U}},
                                                     4U,
                                                     0x7002U));

    ASSERT_NE(client, nullptr);
    EXPECT_TRUE(IsDeployed("bridged_ipc/added_by_the_client"));
}

TEST_F(GatewayIpcBindingMwComComponentTest, AnInstanceSpecifierWithoutTheBridgedPrefixIsRejected)
{
    const auto client =
        CreateClient(*client_runtime_, kSomeipdSpecifierSecondPair, BridgedServices("ipc/bridged", Role::kConsumer));

    EXPECT_EQ(client, nullptr);
}

TEST_F(GatewayIpcBindingMwComComponentTest, ABridgedServiceWithoutEventsIsRejected)
{
    const auto client = CreateClient(
        *client_runtime_, kSomeipdSpecifierSecondPair, BridgedServices("bridged_ipc/bridged", Role::kProvider, {}));

    EXPECT_EQ(client, nullptr);
}

TEST_F(GatewayIpcBindingMwComComponentTest, ADuplicateEventNameIsRejected)
{
    const auto client = CreateClient(*client_runtime_,
                                     kSomeipdSpecifierSecondPair,
                                     BridgedServices("bridged_ipc/bridged",
                                                     Role::kProvider,
                                                     {
                                                         EventConfig{"event_a", MwComEventId{1U}, 128U},
                                                         EventConfig{"event_a", MwComEventId{2U}, 128U},
                                                     }));

    EXPECT_EQ(client, nullptr);
}

TEST_F(GatewayIpcBindingMwComComponentTest, ADuplicateEventIdIsRejected)
{
    // mw::com terminates the process on a duplicate event ID.
    const auto client = CreateClient(*client_runtime_,
                                     kSomeipdSpecifierSecondPair,
                                     BridgedServices("bridged_ipc/bridged",
                                                     Role::kProvider,
                                                     {
                                                         EventConfig{"event_a", MwComEventId{1U}, 128U},
                                                         EventConfig{"event_b", MwComEventId{1U}, 128U},
                                                     }));

    EXPECT_EQ(client, nullptr);
}

TEST_F(GatewayIpcBindingMwComComponentTest, AServiceIdUsedTwiceIsRejected)
{
    // AddServiceConfiguration identifies the services by it.
    auto services = BridgedServices("bridged_ipc/bridged", Role::kConsumer);
    services.push_back(BridgedServices("bridged_ipc/shared_test", Role::kConsumer).front());

    const auto client = CreateClient(*client_runtime_, kSomeipdSpecifierSecondPair, std::move(services));

    EXPECT_EQ(client, nullptr);
}

TEST_F(GatewayIpcBindingMwComComponentTest, AConsumerWithoutSampleBudgetIsRejected)
{
    // Subscribe(0) would succeed but never hand a sample to the application.
    const auto client = CreateClient(
        *client_runtime_,
        kSomeipdSpecifierSecondPair,
        BridgedServices("bridged_ipc/bridged", Role::kConsumer, {EventConfig{"event_a", MwComEventId{1U}, 128U}}, 0U));

    EXPECT_EQ(client, nullptr);
}

TEST_F(GatewayIpcBindingMwComComponentTest, ASampleBudgetBeyondTheSampleSlotsIsRejected)
{
    const auto client = CreateClient(*client_runtime_,
                                     kSomeipdSpecifierSecondPair,
                                     BridgedServices("bridged_ipc/bridged",
                                                     Role::kConsumer,
                                                     {EventConfig{"event_a", MwComEventId{1U}, 128U}},
                                                     kNumberOfSampleSlots + 1U));

    EXPECT_EQ(client, nullptr);
}

TEST_F(GatewayIpcBindingMwComComponentTest, AnEventMissingFromAListedDeploymentIsRejected)
{
    // Deployed in mw_com_config.json, so the binding doesn't add it.
    const auto client = CreateClient(
        *client_runtime_,
        kSomeipdSpecifierSecondPair,
        BridgedServices(
            "bridged_ipc/bridged", Role::kProvider, {EventConfig{"no_such_event", MwComEventId{1U}, 128U}}));

    EXPECT_EQ(client, nullptr);
}

TEST_F(GatewayIpcBindingMwComComponentTest, SomeipdServiceIsOfferedBeforeTheBridgedServices)
{
    const auto server =
        CreateServer(*server_runtime_,
                     kSomeipdSpecifier,
                     [](score::cpp::span<const std::byte>, const AddBridgedServices& add_bridged_services) {
                         return add_bridged_services(BridgedServices("bridged_ipc/bridged", Role::kProvider));
                     });
    ASSERT_NE(server, nullptr);
    ASSERT_TRUE(server->Start().has_value());

    const auto client = CreateClient(
        *client_runtime_, kSomeipdSpecifier, BridgedServices("bridged_ipc/bridged", Role::kConsumer), "test_client");
    ASSERT_NE(client, nullptr);

    // Peer liveness is independent of the bridged services: nothing offers the bridged service
    // locally, yet the peer's binding is up and accepting.
    EXPECT_TRUE(WaitForConnected(*client, true));
}

TEST_F(GatewayIpcBindingMwComComponentTest, TheClientRejectsMoreEventsThanAddServiceConfigurationCarries)
{
    std::vector<EventConfig> events{};
    for (std::size_t index = 0U; index <= BridgedEventSizes::kMaxSize; ++index)
    {
        events.push_back(EventConfig{"event_" + std::to_string(index), static_cast<MwComEventId>(index), 128U});
    }

    const auto client = CreateClient(*client_runtime_,
                                     kSomeipdSpecifierSecondPair,
                                     BridgedServices("bridged_ipc/bridged", Role::kConsumer, std::move(events)));

    EXPECT_EQ(client, nullptr);
}

TEST_F(GatewayIpcBindingMwComComponentTest, TheClientRejectsAGatewayConfigLargerThanAddServiceConfigurationCarries)
{
    const std::vector<std::byte> largest(kMaxServiceConfigurationSize);
    const std::vector<std::byte> too_large(kMaxServiceConfigurationSize + 1U);

    const auto fitting_client =
        CreateClient(*client_runtime_, kSomeipdSpecifierSecondPair, {}, {}, {largest.data(), largest.size()});
    const auto client =
        CreateClient(*client_runtime_, kSomeipdSpecifierSecondPair, {}, {}, {too_large.data(), too_large.size()});

    EXPECT_NE(fitting_client, nullptr);
    EXPECT_EQ(client, nullptr);
}

/// \brief SOCom definition of the bridged test service
socom::ServerServiceInterfaceDefinition MakeBridgedDefinition()
{
    return socom::ServerServiceInterfaceDefinition{
        socom::ServiceInterfaceIdentifier{std::string_view{"bridged_/test/ipc/BridgedService"},
                                          socom::ServiceInterfaceIdentifier::Version{1U, 0U}},
        socom::ToNumOfMethods(0U),
        socom::ToNumOfEvents(2U),
    };
}

socom::ServiceInstance MakeBridgedInstance()
{
    return socom::ServiceInstance{std::string_view{"1"}};
}

std::vector<EventConfig> TwoBridgedEvents(const std::size_t max_payload_size)
{
    return {
        EventConfig{"event_a", MwComEventId{1U}, max_payload_size},
        EventConfig{"event_b", MwComEventId{2U}, max_payload_size},
    };
}

BridgedEventSizes MakeEventSizes(const std::initializer_list<BridgedEventSize> items) noexcept
{
    BridgedEventSizes result{};
    for (const auto& item : items)
    {
        result.data[result.size] = item;
        ++result.size;
    }
    return result;
}

/// \brief Sample size of an offered event, 0 if not offered
std::size_t OfferedSampleSize(const std::string& instance_specifier = "bridged_ipc/bridged",
                              const std::string& event_name = "event_a")
{
    auto specifier = score::mw::com::InstanceSpecifier::Create(std::string{instance_specifier});
    const auto handles = score::mw::com::GenericProxy::FindService(specifier.value());
    if (!handles.has_value() || handles.value().empty())
    {
        return 0U;
    }
    const auto proxy = score::mw::com::GenericProxy::Create(handles.value().front());
    if (!proxy.has_value())
    {
        return 0U;
    }
    const auto events = proxy.value().GetEvents();
    const auto event = events.find(event_name);
    return (event == events.cend()) ? 0U : event->second.GetDataTypeSizeInfo().Size();
}

/// \brief Counts how many times "bridged_ipc/bridged" is unoffered while alive.
class BridgedOfferWatcher
{
  public:
    BridgedOfferWatcher()
    {
        auto specifier = score::mw::com::InstanceSpecifier::Create(std::string{"bridged_ipc/bridged"});
        auto find_handle = score::mw::com::GenericProxy::StartFindService(
            [this](const auto& handles, auto) noexcept {
                if (handles.empty())
                {
                    ++unoffered_count_;
                }
            },
            specifier.value());
        EXPECT_TRUE(find_handle.has_value());
        if (find_handle.has_value())
        {
            find_handle_.emplace(std::move(find_handle).value());
        }
    }

    ~BridgedOfferWatcher()
    {
        if (find_handle_.has_value())
        {
            EXPECT_TRUE(score::mw::com::GenericProxy::StopFindService(find_handle_.value()).has_value());
        }
    }

    BridgedOfferWatcher(const BridgedOfferWatcher&) = delete;
    BridgedOfferWatcher& operator=(const BridgedOfferWatcher&) = delete;
    BridgedOfferWatcher(BridgedOfferWatcher&&) = delete;
    BridgedOfferWatcher& operator=(BridgedOfferWatcher&&) = delete;

    [[nodiscard]] int UnofferedCount() const noexcept
    {
        return unoffered_count_.load();
    }

  private:
    std::atomic<int> unoffered_count_{0};
    std::optional<score::mw::com::FindServiceHandle> find_handle_{};
};

TEST_F(GatewayIpcBindingMwComComponentTest, AddServiceConfigurationTakesExactlyOneSizePerProviderEvent)
{
    const auto bridged_definition = MakeBridgedDefinition();
    const auto bridged_instance = MakeBridgedInstance();
    // The providers only offer while the network side's SOCom service is available.
    ServerConnectorWithCallbacks network{*server_runtime_, bridged_definition, bridged_instance};
    std::atomic<int> handler_calls{0};
    const auto server = CreateServer(
        *server_runtime_,
        kSomeipdSpecifierSecondPair,
        [&handler_calls](score::cpp::span<const std::byte>, const AddBridgedServices& add_bridged_services) {
            ++handler_calls;
            return add_bridged_services(
                BridgedServices("bridged_ipc/keyed_sizes", Role::kProvider, TwoBridgedEvents(0U), 4U, 0x7003U));
        });
    ASSERT_NE(server, nullptr);
    ASSERT_TRUE(server->Start().has_value());

    // Act as gatewayd.
    auto specifier = score::mw::com::InstanceSpecifier::Create(std::string{kSomeipdSpecifierSecondPair});
    const auto handles = SomeipdServiceProxy::FindService(specifier.value());
    ASSERT_TRUE(handles.has_value());
    ASSERT_FALSE(handles.value().empty());
    auto proxy = SomeipdServiceProxy::Create(handles.value().front());
    ASSERT_TRUE(proxy.has_value());

    // Each reply holds the only call slot. Drop it before the next call.
    const auto call = [&proxy](const BridgedEventSizes& sizes) -> std::optional<bool> {
        auto configuration = std::make_unique<ServiceConfiguration>();
        configuration->event_sizes = sizes;
        const auto result = proxy.value().add_service_configuration(*configuration);
        return result.has_value() ? std::optional<bool>{*result.value()} : std::nullopt;
    };

    // event_a has ID 1, event_b has ID 2.
    struct TestCase
    {
        const char* description;
        BridgedEventSizes sizes;
        bool expected;
    };
    const std::vector<TestCase> test_cases{
        {"too_few_event_sizes", MakeEventSizes({{0x7003U, 1U, 100U}}), false},
        {"unknown_event_id", MakeEventSizes({{0x7003U, 1U, 100U}, {0x7003U, 3U, 5000U}}), false},
        {"duplicate_event_id", MakeEventSizes({{0x7003U, 1U, 100U}, {0x7003U, 1U, 5000U}}), false},
        {"unknown_service_id", MakeEventSizes({{0x7003U, 1U, 100U}, {0x7008U, 2U, 5000U}}), false},
        {"too_many_event_sizes",
         MakeEventSizes({{0x7003U, 1U, 100U}, {0x7003U, 2U, 5000U}, {0x7008U, 1U, 100U}}),
         false},
        {"valid_reverse_order", MakeEventSizes({{0x7003U, 2U, 5000U}, {0x7003U, 1U, 100U}}), true},
        {"duplicate_valid_call_is_cached", MakeEventSizes({{0x7003U, 2U, 5000U}, {0x7003U, 1U, 100U}}), true},
    };
    for (const auto& test_case : test_cases)
    {
        SCOPED_TRACE(test_case.description);
        EXPECT_EQ(call(test_case.sizes), std::optional<bool>{test_case.expected});
    }

    // 5 rejected calls + 1 accepted call reach the handler; the duplicate accepted call does not.
    EXPECT_EQ(handler_calls.load(), 6);
    EXPECT_EQ(OfferedSampleSize("bridged_ipc/keyed_sizes", "event_a"),
              SampleSize(EventConfig{"event_a", MwComEventId{1U}, 100U}));
    EXPECT_EQ(OfferedSampleSize("bridged_ipc/keyed_sizes", "event_b"),
              SampleSize(EventConfig{"event_b", MwComEventId{2U}, 5000U}));
}

TEST_F(GatewayIpcBindingMwComComponentTest, GatewaydSendsItsConfigurationAgainWhenSomeipdRestarts)
{
    const auto bridged_definition = MakeBridgedDefinition();
    const auto bridged_instance = MakeBridgedInstance();
    // Belongs to the someipd runtime, which outlives both someipd instances.
    ServerConnectorWithCallbacks network{*server_runtime_, bridged_definition, bridged_instance};
    const auto accept_bridged = [](score::cpp::span<const std::byte>, const AddBridgedServices& add_bridged_services) {
        return add_bridged_services(BridgedServices("bridged_ipc/bridged", Role::kProvider, TwoBridgedEvents(0U)));
    };
    auto server = CreateServer(*server_runtime_, kSomeipdSpecifierSecondPair, accept_bridged);
    ASSERT_NE(server, nullptr);
    ASSERT_TRUE(server->Start().has_value());
    auto client = CreateClient(*client_runtime_,
                               kSomeipdSpecifierSecondPair,
                               BridgedServices("bridged_ipc/bridged", Role::kConsumer, TwoBridgedEvents(8232U)));
    ASSERT_NE(client, nullptr);
    ClientConnectorWithCallbacks application{*client_runtime_, bridged_definition, bridged_instance};

    server.reset();
    ASSERT_EQ(application.client_disconnected_promise.get_future().wait_for(kDiscoveryTimeout),
              std::future_status::ready);
    ASSERT_FALSE(WaitForConnected(*client, false));

    // The restarted someipd only offers once gatewayd sends its configuration again.
    application.ExpectClientConnected(bridged_definition);
    auto restarted_server = CreateServer(*server_runtime_, kSomeipdSpecifierSecondPair, accept_bridged);
    ASSERT_NE(restarted_server, nullptr);
    ASSERT_TRUE(restarted_server->Start().has_value());
    ASSERT_EQ(application.client_connected_promise.get_future().wait_for(kDiscoveryTimeout), std::future_status::ready);

    EXPECT_EQ(OfferedSampleSize(), kSamplePrefixSize + 8232U);

    // Destroy the consumer before the provider so its proxy releases the LoLa shared-memory
    // usage lock before restarted_server goes out of scope.
    client.reset();
}

TEST_F(GatewayIpcBindingMwComComponentTest, SomeipdKeepsTheServicesWhenGatewaydRestarts)
{
    const auto bridged_definition = MakeBridgedDefinition();
    const auto bridged_instance = MakeBridgedInstance();
    std::atomic<int> handler_calls{0};
    auto server = CreateServer(
        *server_runtime_,
        kSomeipdSpecifierSecondPair,
        [&handler_calls](score::cpp::span<const std::byte>, const AddBridgedServices& add_bridged_services) {
            // As someipd does, add the service only once.
            return (++handler_calls == 1) &&
                   add_bridged_services(BridgedServices("bridged_ipc/bridged", Role::kProvider, TwoBridgedEvents(0U)));
        });
    ASSERT_NE(server, nullptr);
    ASSERT_TRUE(server->Start().has_value());
    ServerConnectorWithCallbacks network{*server_runtime_, bridged_definition, bridged_instance};
    {
        const auto client =
            CreateClient(*client_runtime_,
                         kSomeipdSpecifierSecondPair,
                         BridgedServices("bridged_ipc/bridged", Role::kConsumer, TwoBridgedEvents(8232U)));
        ASSERT_NE(client, nullptr);
        ASSERT_TRUE(WaitForConnected(*client, true));
    }

    // A re-offer would show up as an empty handle container.
    const BridgedOfferWatcher offer_watcher{};

    // SomeipdService is already offered. The configuration is sent before CreateClient() returns.

    // Same configuration: accepted without the handler, providers kept.
    {
        const auto client =
            CreateClient(*client_runtime_,
                         kSomeipdSpecifierSecondPair,
                         BridgedServices("bridged_ipc/bridged", Role::kConsumer, TwoBridgedEvents(8232U)));
        ASSERT_NE(client, nullptr);
        EXPECT_TRUE(client->IsConnected());
        ClientConnectorWithCallbacks application{*client_runtime_, bridged_definition, bridged_instance};
    }
    EXPECT_EQ(handler_calls.load(), 1);

    // Larger event_a: rejected.
    auto client = CreateClient(*client_runtime_,
                               kSomeipdSpecifierSecondPair,
                               BridgedServices("bridged_ipc/bridged",
                                               Role::kConsumer,
                                               {
                                                   EventConfig{"event_a", MwComEventId{1U}, 9000U},
                                                   EventConfig{"event_b", MwComEventId{2U}, 8232U},
                                               }));
    ASSERT_NE(client, nullptr);
    EXPECT_FALSE(client->IsConnected());

    EXPECT_EQ(handler_calls.load(), 2);
    EXPECT_EQ(OfferedSampleSize(), kSamplePrefixSize + 8232U);
    EXPECT_EQ(offer_watcher.UnofferedCount(), 0);
}

TEST_F(GatewayIpcBindingMwComComponentTest, SomeipdOffersTheServicesOfTwoGatewayds)
{
    const auto bridged_definition = MakeBridgedDefinition();
    const auto bridged_instance = MakeBridgedInstance();
    // SOCom allows one client per service instance and runtime.
    const socom::ServiceInstance second_instance{std::string_view{"2"}};
    ServerConnectorWithCallbacks first_network{*server_runtime_, bridged_definition, bridged_instance};
    ServerConnectorWithCallbacks second_network{*server_runtime_, bridged_definition, second_instance};
    const std::vector<std::byte> first_gateway_config{std::byte{1}};
    const std::vector<std::byte> second_gateway_config{std::byte{2}};
    const auto server =
        CreateServer(*server_runtime_,
                     kSomeipdSpecifierSecondPair,
                     [&second_instance](score::cpp::span<const std::byte> gateway_config,
                                        const AddBridgedServices& add_bridged_services) {
                         if (gateway_config.empty())
                         {
                             return false;
                         }
                         if (gateway_config.front() == std::byte{1})
                         {
                             return add_bridged_services(BridgedServices(
                                 "bridged_ipc/of_first_gatewayd", Role::kProvider, TwoBridgedEvents(0U), 4U, 0x7004U));
                         }
                         if (gateway_config.front() == std::byte{2})
                         {
                             auto services = BridgedServices(
                                 "bridged_ipc/of_second_gatewayd", Role::kProvider, TwoBridgedEvents(0U), 4U, 0x7005U);
                             services.front().instance = second_instance;
                             return add_bridged_services(services);
                         }
                         return false;
                     });
    ASSERT_NE(server, nullptr);
    ASSERT_TRUE(server->Start().has_value());

    const auto first_gatewayd = CreateClient(
        *client_runtime_,
        kSomeipdSpecifierSecondPair,
        BridgedServices("bridged_ipc/of_first_gatewayd", Role::kConsumer, TwoBridgedEvents(100U), 4U, 0x7004U),
        "first_gatewayd",
        {first_gateway_config.data(), first_gateway_config.size()});
    ASSERT_NE(first_gatewayd, nullptr);
    const socom::Runtime::Uptr second_gatewayd_runtime = score::socom::CreateRuntime();
    auto second_gatewayd_services =
        BridgedServices("bridged_ipc/of_second_gatewayd", Role::kConsumer, TwoBridgedEvents(200U), 4U, 0x7005U);
    second_gatewayd_services.front().instance = second_instance;
    const auto second_gatewayd = CreateClient(*second_gatewayd_runtime,
                                              kSomeipdSpecifierSecondPair,
                                              std::move(second_gatewayd_services),
                                              "second_gatewayd",
                                              {second_gateway_config.data(), second_gateway_config.size()});
    ASSERT_NE(second_gatewayd, nullptr);

    EXPECT_TRUE(WaitForConnected(*first_gatewayd, true));
    EXPECT_TRUE(WaitForConnected(*second_gatewayd, true));
    EXPECT_EQ(OfferedSampleSize("bridged_ipc/of_first_gatewayd"),
              SampleSize(EventConfig{"event_a", MwComEventId{1U}, 100U}));
    EXPECT_EQ(OfferedSampleSize("bridged_ipc/of_second_gatewayd"),
              SampleSize(EventConfig{"event_a", MwComEventId{1U}, 200U}));
}

TEST_F(GatewayIpcBindingMwComComponentTest, SomeipdRemovesTheBridgedServicesOfARejectedCall)
{
    const auto bridged_definition = MakeBridgedDefinition();
    const auto bridged_instance = MakeBridgedInstance();
    ServerConnectorWithCallbacks network{*server_runtime_, bridged_definition, bridged_instance};
    std::atomic<int> handler_calls{0};
    const auto server = CreateServer(
        *server_runtime_,
        kSomeipdSpecifierSecondPair,
        [&handler_calls](score::cpp::span<const std::byte>, const AddBridgedServices& add_bridged_services) {
            ++handler_calls;
            // As someipd does when a later step fails.
            static_cast<void>(add_bridged_services(
                BridgedServices("bridged_ipc/rejected", Role::kProvider, TwoBridgedEvents(0U), 4U, 0x7006U)));
            return false;
        });
    ASSERT_NE(server, nullptr);
    ASSERT_TRUE(server->Start().has_value());

    // SomeipdService is already offered. The configuration is sent before CreateClient() returns.
    const auto client =
        CreateClient(*client_runtime_,
                     kSomeipdSpecifierSecondPair,
                     BridgedServices("bridged_ipc/rejected", Role::kConsumer, TwoBridgedEvents(100U), 4U, 0x7006U));
    ASSERT_NE(client, nullptr);

    EXPECT_EQ(handler_calls.load(), 1);
    EXPECT_FALSE(client->IsConnected());
    EXPECT_EQ(OfferedSampleSize("bridged_ipc/rejected"), 0U);
}

}  // namespace
}  // namespace score::gateway_ipc_binding::mw_com
