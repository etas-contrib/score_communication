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
#include "score/socom/error.h"

#include <gtest/gtest.h>

#include <string_view>

namespace score::socom
{
namespace
{

TEST(ErrorTest, MakeErrorMapsServiceNotAvailable)
{
    const score::result::Error err{MakeError(Error::kRuntimeErrorServiceNotAvailable)};
    EXPECT_EQ(*err, static_cast<int>(Error::kRuntimeErrorServiceNotAvailable));
    EXPECT_EQ(err.Message(), "Service not available");
    EXPECT_TRUE(err.UserMessage().empty());
}

TEST(ErrorTest, MakeErrorMapsRequestRejected)
{
    const score::result::Error err{MakeError(Error::kRuntimeErrorRequestRejected)};
    EXPECT_EQ(*err, static_cast<int>(Error::kRuntimeErrorRequestRejected));
    EXPECT_EQ(err.Message(), "Request rejected");
}

TEST(ErrorTest, MakeErrorMapsIdOutOfRange)
{
    const score::result::Error err{MakeError(Error::kLogicErrorIdOutOfRange)};
    EXPECT_EQ(*err, static_cast<int>(Error::kLogicErrorIdOutOfRange));
    EXPECT_EQ(err.Message(), "ID out of range");
}

TEST(ErrorTest, MakeErrorMapsMalformedPayload)
{
    const score::result::Error err{MakeError(Error::kRuntimeErrorMalformedPayload)};
    EXPECT_EQ(*err, static_cast<int>(Error::kRuntimeErrorMalformedPayload));
    EXPECT_EQ(err.Message(), "Malformed payload");
}

TEST(ErrorTest, MakeErrorMapsPermissionNotAllowed)
{
    const score::result::Error err{MakeError(Error::kRuntimeErrorPermissionNotAllowed)};
    EXPECT_EQ(*err, static_cast<int>(Error::kRuntimeErrorPermissionNotAllowed));
    EXPECT_EQ(err.Message(), "Permission not allowed");
}

TEST(ErrorTest, MakeErrorFallsBackToUnknownMessage)
{
    const score::result::Error err{MakeError(static_cast<Error>(-1))};
    EXPECT_EQ(err.Message(), "Unknown Error");
}

TEST(ErrorTest, MakeErrorPreservesUserMessage)
{
    constexpr std::string_view kUserMessage{"test user message"};
    const score::result::Error err{MakeError(Error::kRuntimeErrorRequestRejected, kUserMessage)};
    EXPECT_EQ(err.UserMessage(), kUserMessage);
}

TEST(ServerConnectorErrorTest, MakeErrorMapsIdOutOfRange)
{
    const score::result::Error err{MakeError(ServerConnectorError::kLogicErrorIdOutOfRange)};
    EXPECT_EQ(*err, static_cast<int>(ServerConnectorError::kLogicErrorIdOutOfRange));
    EXPECT_EQ(err.Message(), "ID out of range");
    EXPECT_TRUE(err.UserMessage().empty());
}

TEST(ServerConnectorErrorTest, MakeErrorMapsNoClientSubscribedForEvent)
{
    const score::result::Error err{MakeError(ServerConnectorError::kRuntimeErrorNoClientSubscribedForEvent)};
    EXPECT_EQ(*err, static_cast<int>(ServerConnectorError::kRuntimeErrorNoClientSubscribedForEvent));
    EXPECT_EQ(err.Message(), "No client subscribed for event");
}

TEST(ServerConnectorErrorTest, MakeErrorFallsBackToUnknownMessage)
{
    const score::result::Error err{MakeError(static_cast<ServerConnectorError>(-1))};
    EXPECT_EQ(err.Message(), "Unknown Error");
}

TEST(ServerConnectorErrorTest, MakeErrorPreservesUserMessage)
{
    constexpr std::string_view kUserMessage{"test user message"};
    const score::result::Error err{MakeError(ServerConnectorError::kLogicErrorIdOutOfRange, kUserMessage)};
    EXPECT_EQ(err.UserMessage(), kUserMessage);
}

TEST(ConstructionErrorTest, MakeErrorMapsDuplicateService)
{
    const score::result::Error err{MakeError(ConstructionError::kDuplicateService)};
    EXPECT_EQ(*err, static_cast<int>(ConstructionError::kDuplicateService));
    EXPECT_EQ(err.Message(), "Duplicate service");
    EXPECT_TRUE(err.UserMessage().empty());
}

TEST(ConstructionErrorTest, MakeErrorMapsDuplicateClient)
{
    const score::result::Error err{MakeError(ConstructionError::kDuplicateClient)};
    EXPECT_EQ(*err, static_cast<int>(ConstructionError::kDuplicateClient));
    EXPECT_EQ(err.Message(), "Duplicate client");
}

TEST(ConstructionErrorTest, MakeErrorMapsCallbackMissing)
{
    const score::result::Error err{MakeError(ConstructionError::kCallbackMissing)};
    EXPECT_EQ(*err, static_cast<int>(ConstructionError::kCallbackMissing));
    EXPECT_EQ(err.Message(), "Callback missing");
}

TEST(ConstructionErrorTest, MakeErrorFallsBackToUnknownMessage)
{
    const score::result::Error err{MakeError(static_cast<ConstructionError>(-1))};
    EXPECT_EQ(err.Message(), "Unknown Error");
}

TEST(ConstructionErrorTest, MakeErrorPreservesUserMessage)
{
    constexpr std::string_view kUserMessage{"test user message"};
    const score::result::Error err{MakeError(ConstructionError::kDuplicateClient, kUserMessage)};
    EXPECT_EQ(err.UserMessage(), kUserMessage);
}

}  // namespace
}  // namespace score::socom
