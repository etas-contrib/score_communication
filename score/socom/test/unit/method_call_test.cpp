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
#include "score/socom/server_t.h"
#include "score/socom/single_connection_test_fixture.h"
#include "score/socom/utilities.h"
#include "score/socom/vector_payload.h"

#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <tuple>
#include <utility>
#include <variant>

namespace score::socom
{
namespace
{

using ::testing::_;
using ::testing::Values;
using ::testing::WithParamInterface;

void Trace(const char* const requirements, const char* const given, const char* const when, const char* const then)
{
    ::testing::Test::RecordProperty("lobster-tracing", requirements);
    ::testing::Test::RecordProperty("given", given);
    ::testing::Test::RecordProperty("when", when);
    ::testing::Test::RecordProperty("then", then);
}

using Me = Error;
using Ar = ApplicationReturn;
using Ae = ApplicationError;
using InputExpected = std::shared_ptr<std::tuple<MethodResult, MethodResult>>;

template <typename T, typename U>
InputExpected CreateResults(T result, U expected_result)
{
    return std::make_shared<std::tuple<MethodResult, MethodResult>>(MethodResult{std::move(result)},
                                                                    MethodResult{std::move(expected_result)});
}

TEST(MethodTypeTest, MethodResultEqualityAndInequalityOperators)
{
    const auto ar = MethodResult{ApplicationReturn{}};
    const auto ae = MethodResult{ApplicationError{}};
    const auto me = MethodResult{Error::kRuntimeErrorRequestRejected};
    const auto ae_code = MethodResult{ApplicationError{10}};
    const auto ae_payload = MethodResult{ApplicationError{MakeVectorPayload(VectorBuffer{10U})}};

    EXPECT_EQ(ar, ar);
    EXPECT_EQ(ae, ae);
    EXPECT_FALSE(ae != ae);
    EXPECT_EQ(me, me);
    EXPECT_NE(ar, ae);
    EXPECT_NE(ar, me);
    EXPECT_NE(ae, me);
    EXPECT_FALSE(ae == ae_code);
    EXPECT_TRUE(ae != ae_code);
    EXPECT_FALSE(ae == ae_payload);
    EXPECT_TRUE(ae != ae_payload);

    const auto vector_payload1 = MakeVectorPayload(MakeVectorBuffer(1U, 2U, 3U, 4U, 5U));
    const auto vector_payload1_copy = MakeVectorPayload(MakeVectorBuffer(1U, 2U, 3U, 4U, 5U));
    const auto vector_payload3 = MakeVectorPayload(MakeVectorBuffer(1U, 2U, 7U, 6U, 5U));
    const auto vector_payload4 = MakeVectorPayload(MakeVectorBuffer(9U, 8U, 3U, 4U, 5U));
    const auto ar1 = ApplicationReturn{ClonePayload(vector_payload1)};
    const auto ar1_copy = ApplicationReturn{ClonePayload(vector_payload1_copy)};
    const auto ar2 = ApplicationReturn{ClonePayload(vector_payload1)};
    const auto ar3 = ApplicationReturn{ClonePayload(vector_payload3)};
    const auto ar4 = ApplicationReturn{ClonePayload(vector_payload4)};

    EXPECT_TRUE(ar1 == ar2);
    EXPECT_FALSE(ar1 == ar3);
    EXPECT_FALSE(ar1 == ar4);
    EXPECT_FALSE(ar1 != ar1_copy);
}

// NOLINTNEXTLINE(fuchsia-multiple-inheritance): standard GoogleTest pattern for parameterized fixture
class MethodCallTest : public SingleConnectionTest, public WithParamInterface<InputExpected>
{
  protected:
    ServerData server{connector_factory};
    ClientData client{connector_factory};

    const MethodResult& input_result{std::get<0>(*GetParam())};
    const MethodResult& expected_result{std::get<1>(*GetParam())};
};

TEST_P(MethodCallTest, ClientSendsFireAndForgetMethodCallToServer)
{
    const auto& call_received = server.ExpectAndRespondMethodCalls(1U, kMethodId, InputData(), input_result);

    client.CallMethodFireAndForget(kMethodId, InputData());
    WaitForAtomics(call_received);
}

TEST_P(MethodCallTest, ClientCallsMethodAndReceivesResponseFromServer)
{
    server.ExpectAndRespondMethodCalls(1U, kMethodId, InputData(), input_result);
    client.ExpectAndCallMethod(kMethodId, InputData(), expected_result);
}

INSTANTIATE_TEST_SUITE_P(MethodCallTestInstance,
                         MethodCallTest,
                         Values(CreateResults(Ar{}, Ar{}),
                                CreateResults(Ar{ClonePayload(ErrorData())}, Ar{ClonePayload(ErrorData())}),
                                CreateResults(Ar{ClonePayload(InputData())}, Ar{ClonePayload(InputData())}),
                                CreateResults(Ar{ClonePayload(EmptyPayload())}, Ar{ClonePayload(EmptyPayload())}),
                                CreateResults(Me::kRuntimeErrorRequestRejected, Me::kRuntimeErrorRequestRejected)));

using AllocateMethodPayloadTest = SingleConnectionTest;

TEST_F(AllocateMethodPayloadTest, AllocateMethodPayloadWithOutOfBoundsMethodIdReturnsLogicError)
{
    Trace("Socom.CR_Socom_NoExceptionsAndErrorReporting",
          "a connected client connector",
          "AllocateMethodCallPayload is called with an out-of-range method identifier",
          "Error::kLogicErrorIdOutOfRange is returned via score::Result");

    ServerData server{connector_factory};
    ClientData client{connector_factory};

    const auto payload = client.AllocateMethodCallPayload(static_cast<MethodId>(kMethodId + 1U));
    EXPECT_FALSE(payload);
    EXPECT_EQ(payload.error(), Error::kLogicErrorIdOutOfRange);
}

TEST_F(AllocateMethodPayloadTest, AllocateMethodPayloadWithoutConnectedServerReturnsServiceNotAvailableError)
{
    Trace("Socom.CR_Socom_NoExceptionsAndErrorReporting",
          "a client connector without a connected server",
          "AllocateMethodCallPayload is called",
          "Error::kRuntimeErrorServiceNotAvailable is returned via score::Result");

    ClientData client{connector_factory, ClientData::NoConnectHelper::kNoConnect};

    const auto payload = client.AllocateMethodCallPayload(kMethodId);
    EXPECT_FALSE(payload);
    EXPECT_EQ(payload.error(), Error::kRuntimeErrorServiceNotAvailable);
}

TEST_F(AllocateMethodPayloadTest, AllocateMethodPayloadWithConnectedServerReturnsPayload)
{
    ServerData server{connector_factory};
    ClientData client{connector_factory};

    score::Result<WritablePayload> wpayload{MakeWritableVectorPayload(64U)};
    const auto* const ptr = wpayload->Data().data();

    const auto& expect_method_payload_allocation = server.ExpectMethodAllocatePayload(kMethodId, std::move(wpayload));

    const auto payload = client.AllocateMethodCallPayload(kMethodId);
    EXPECT_TRUE(payload);
    EXPECT_EQ(payload->Data().data(), ptr);
    WaitForAtomics(expect_method_payload_allocation);
}

TEST_F(AllocateMethodPayloadTest, ServerReceivesReplyPayloadAndRespondsToMethodCall)
{
    ServerData server{connector_factory};
    ClientData client{connector_factory};

    std::optional<WritablePayload> reply_payload{MakeWritableVectorPayload(64U)};
    const auto* const ptr = reply_payload->Data().data();

    MethodReplyCallbackMock method_reply_callback_mock;

    auto reply_data_fut = server.ExpectAndReturnMethodCall(kMethodId, InputData());
    client.CallMethod(
        kMethodId, InputData(), MethodCallReplyData{method_reply_callback_mock.AsFunction(), std::move(reply_payload)});

    auto reply_data = reply_data_fut.get();
    ASSERT_TRUE(reply_data);
    ASSERT_TRUE(reply_data->GetReplyPayload().has_value());
    EXPECT_EQ(reply_data->GetReplyPayload()->Data().data(), ptr);

    EXPECT_CALL(method_reply_callback_mock, Call(_)).WillOnce([ptr](const auto& mr) {
        ASSERT_TRUE(std::holds_alternative<ApplicationReturn>(mr));
        const auto& ar = std::get<ApplicationReturn>(mr);
        EXPECT_EQ(ptr, ar.payload.Data().data());
    });
    reply_data->Reply(MethodResult{ApplicationReturn{Payload{std::move(*reply_data->GetReplyPayload())}}});
}

}  // namespace
}  // namespace score::socom
