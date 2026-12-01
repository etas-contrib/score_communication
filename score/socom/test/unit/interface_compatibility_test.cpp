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
#include "score/socom/clients_t.h"
#include "score/socom/connector_factory.h"
#include "score/socom/server_t.h"
#include "score/socom/service_interface_identifier.h"
#include "score/socom/utilities.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <atomic>
#include <functional>
#include <limits>
#include <ostream>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>

using ::testing::TestParamInfo;
using ::testing::Values;

namespace score::socom
{
namespace
{

enum class Expectation
{
    kConnect,
    kNoConnect,
};

std::ostream& operator<<(std::ostream& out, const Expectation& e)
{
    if (Expectation::kConnect == e)
    {
        out << "connect";
    }
    else
    {
        out << "no_connect";
    }
    return out;
}

using CheckLog = std::function<void()>;

using InterfaceConfigurationAndExpectedConnection =
    std::tuple<ServerServiceInterfaceDefinition, ServerServiceInterfaceDefinition, Expectation>;

class InterfaceCompatibilityTest : public ::testing::TestWithParam<InterfaceConfigurationAndExpectedConnection>
{
  protected:
    const ServiceInstance instance{"VersionCompatibilityTest", utils::string_registry::LiteralTag{}};
};

CheckLog ExpectLogs(const Expectation expected_connection,
                    const ServerServiceInterfaceDefinition& client_conf,
                    const ServerServiceInterfaceDefinition& server_conf)
{
    if ((Expectation::kNoConnect == expected_connection) &&
        (client_conf.GetInterface().version.major == server_conf.GetInterface().version.major) &&
        (client_conf.GetInterface().id == server_conf.GetInterface().id))
    {
        testing::internal::CaptureStdout();
        return []() {
            constexpr auto kExpectedMessage = "SOCom error: Bind client to server - minor version incompatible";
            const auto output_cout = testing::internal::GetCapturedStdout();
            ASSERT_THAT(output_cout, ::testing::HasSubstr(kExpectedMessage));
        };
    }
    return []() {};
}

TEST_P(InterfaceCompatibilityTest, ServerCreatedBeforeClient)
{
    const auto& client_conf = std::get<0>(GetParam());
    const auto& server_conf = std::get<1>(GetParam());
    const auto& expected_connection = std::get<2>(GetParam());

    auto log_expectation = ExpectLogs(expected_connection, client_conf, server_conf);

    ConnectorFactory factory{client_conf, instance};
    ServerData server{factory, server_conf, instance};
    if (Expectation::kConnect == expected_connection)
    {
        ClientData client1{factory};
    }
    else
    {
        ClientData client1{factory, ClientData::NoConnectHelper::kNoConnect};
    }

    log_expectation();
}

TEST_P(InterfaceCompatibilityTest, ClientCreatedBeforeServer)
{
    const auto& client_conf = std::get<0>(GetParam());
    const auto& server_conf = std::get<1>(GetParam());
    const auto& expected_connection = std::get<2>(GetParam());

    auto log_expectation = ExpectLogs(expected_connection, client_conf, server_conf);

    ConnectorFactory factory{client_conf, instance};
    ClientData client{factory, ClientData::NoConnectHelper::kNoConnect};

    const std::atomic<bool>* not_available = nullptr;
    const std::atomic<bool>* available = nullptr;

    if (Expectation::kConnect == expected_connection)
    {
        not_available = &client.ExpectServiceStateChange(ServiceState::kNotAvailable);
        available = &client.ExpectServiceStateChange(ServiceState::kAvailable);
    }

    {
        ServerData server{factory, server_conf, instance};
        if (Expectation::kConnect == expected_connection)
        {
            ASSERT_NE(nullptr, available);
            WaitForAtomics(*available);
        }
    }

    if (Expectation::kConnect == expected_connection)
    {
        ASSERT_NE(nullptr, not_available);
        WaitForAtomics(*not_available);
    }

    log_expectation();
}

InterfaceConfigurationAndExpectedConnection CreateConf(const ServiceInterfaceIdentifier& client,
                                                       const ServiceInterfaceIdentifier& server,
                                                       const Expectation& expected_connection)
{
    using ServerConf = ServerServiceInterfaceDefinition;
    return std::make_tuple(ServerConf{client, {}, {}}, ServerConf{server, {}, {}}, expected_connection);
}

constexpr std::string_view kId0{"0"};
constexpr std::string_view kId1{"1"};
constexpr std::string_view kEmptyId{""};
constexpr std::string_view kHugeId{"biggest interface id on earth with huge text description"};

using MajorType = decltype(ServiceInterfaceIdentifier::Version::major);
using MinorType = decltype(ServiceInterfaceIdentifier::Version::minor);
constexpr auto kMinMajor = std::numeric_limits<MajorType>::min();
constexpr auto kMaxMajor = std::numeric_limits<MajorType>::max();
constexpr auto kMinMinor = std::numeric_limits<MinorType>::min();
constexpr auto kMaxMinor = std::numeric_limits<MinorType>::max();

constexpr auto kMinVersion = ServiceInterfaceIdentifier::Version{kMinMajor, kMinMinor};
constexpr auto kMaxVersion = ServiceInterfaceIdentifier::Version{kMaxMajor, kMaxMinor};

ServiceInterfaceIdentifier MakeDefaultInterface()
{
    return ServiceInterfaceIdentifier{kId0, kMinVersion};
}

std::string ReadableTestNames(const TestParamInfo<InterfaceConfigurationAndExpectedConnection>& param)
{
    const auto& client_conf = std::get<0>(param.param);
    const auto& server_conf = std::get<1>(param.param);
    const auto& expected_connection = std::get<2>(param.param);
    std::stringstream ss;
    ss << "id_" << (client_conf.GetInterface().id == server_conf.GetInterface().id ? "match" : "mismatch");

    if (client_conf.GetInterface().version == server_conf.GetInterface().version)
    {
        ss << "_and_version_match";
    }
    else
    {
        ss << "_and_major_version_"
           << (client_conf.GetInterface().version.major == server_conf.GetInterface().version.major ? "match"
                                                                                                    : "mismatch");
        ss << "_and_client_minor_version_is_"
           << (client_conf.GetInterface().version.minor <= server_conf.GetInterface().version.minor ? "lower_equal"
                                                                                                    : "greater");
    }
    ss << "_expect_" << expected_connection;
    ss << "_" << param.index;

    return ss.str();
}

INSTANTIATE_TEST_SUITE_P(
    Identifier,
    InterfaceCompatibilityTest,
    Values(CreateConf(MakeDefaultInterface(), MakeDefaultInterface(), Expectation::kConnect),
           CreateConf(MakeDefaultInterface(), ServiceInterfaceIdentifier{kId1, kMinVersion}, Expectation::kNoConnect),
           CreateConf(ServiceInterfaceIdentifier{kEmptyId, kMinVersion},
                      ServiceInterfaceIdentifier{kEmptyId, kMinVersion},
                      Expectation::kConnect),
           CreateConf(ServiceInterfaceIdentifier{kHugeId, kMinVersion},
                      ServiceInterfaceIdentifier{kHugeId, kMinVersion},
                      Expectation::kConnect)),
    ReadableTestNames);

INSTANTIATE_TEST_SUITE_P(
    Version,
    InterfaceCompatibilityTest,
    Values(
        CreateConf(MakeDefaultInterface(), MakeDefaultInterface(), Expectation::kConnect),
        CreateConf(ServiceInterfaceIdentifier{kId0, {10U, kMinMinor}}, MakeDefaultInterface(), Expectation::kNoConnect),
        CreateConf(MakeDefaultInterface(), ServiceInterfaceIdentifier{kId0, {10U, kMinMinor}}, Expectation::kNoConnect),
        CreateConf(ServiceInterfaceIdentifier{kId0, {kMinMajor, 10U}}, MakeDefaultInterface(), Expectation::kNoConnect),
        CreateConf(MakeDefaultInterface(), ServiceInterfaceIdentifier{kId0, {kMinMajor, 10U}}, Expectation::kConnect),
        CreateConf(ServiceInterfaceIdentifier{kId0, {kMaxMajor, kMinMinor}},
                   MakeDefaultInterface(),
                   Expectation::kNoConnect),
        CreateConf(MakeDefaultInterface(),
                   ServiceInterfaceIdentifier{kId0, {kMaxMajor, kMinMinor}},
                   Expectation::kNoConnect),
        CreateConf(ServiceInterfaceIdentifier{kId0, {kMinMajor, kMaxMinor}},
                   MakeDefaultInterface(),
                   Expectation::kNoConnect),
        CreateConf(MakeDefaultInterface(),
                   ServiceInterfaceIdentifier{kId0, {kMinMajor, kMaxMinor}},
                   Expectation::kConnect),
        CreateConf(ServiceInterfaceIdentifier{kId0, kMaxVersion},
                   ServiceInterfaceIdentifier{kId0, kMaxVersion},
                   Expectation::kConnect)),
    ReadableTestNames);

}  // namespace
}  // namespace score::socom
