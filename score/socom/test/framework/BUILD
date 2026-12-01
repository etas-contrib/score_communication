# *******************************************************************************
# Copyright (c) 2025 Contributors to the Eclipse Foundation
#
# See the NOTICE file(s) distributed with this work for additional
# information regarding copyright ownership.
#
# This program and the accompanying materials are made available under the
# terms of the Apache License Version 2.0 which is available at
# https://www.apache.org/licenses/LICENSE-2.0
#
# SPDX-License-Identifier: Apache-2.0
# *******************************************************************************

load("@rules_cc//cc:defs.bzl", "cc_library")

cc_library(
    name = "socom_test_framework",
    testonly = True,
    srcs = [
        "src/clients_t.cpp",
        "src/connector_factory.cpp",
        "src/multi_threaded_test_template.cpp",
        "src/server_t.cpp",
        "src/single_connection_test_fixture.cpp",
        "src/socom_mocks.cpp",
        "src/temporary_event_subscription.cpp",
        "src/utilities.cpp",
        "src/vector_payload.cpp",
    ],
    hdrs = [
        "inc/score/socom/clients_t.h",
        "inc/score/socom/connector_factory.h",
        "inc/score/socom/multi_threaded_test_template.h",
        "inc/score/socom/server_t.h",
        "inc/score/socom/single_connection_test_fixture.h",
        "inc/score/socom/socom_mocks.h",
        "inc/score/socom/temporary_event_subscription.h",
        "inc/score/socom/utilities.h",
        "inc/score/socom/vector_payload.h",
    ],
    strip_include_prefix = "inc",
    visibility = ["//score/socom:__subpackages__"],
    deps = [
        "//score/socom",
        "//score/socom:mock",
        "@googletest//:gtest_for_library",
    ],
)
