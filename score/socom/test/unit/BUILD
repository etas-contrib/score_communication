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

load("//quality/unit_testing:unit_testing.bzl", "cc_unit_test")

cc_unit_test(
    name = "socom_test",
    srcs = [
        "client_test.cpp",
        "connection_test.cpp",
        "error_test.cpp",
        "event_test.cpp",
        "interface_compatibility_test.cpp",
        "method_call_test.cpp",
        "mock_test.cpp",
        "move_only_function_mock_test.cpp",
        "multi_connection_test.cpp",
        "multiple_runtimes_test.cpp",
        "payload_test.cpp",
        "runtime_test.cpp",
        "server_test.cpp",
        "service_interface_identifier_test.cpp",
        "smoke_test.cpp",
    ],
    linkstatic = True,
    visibility = ["//score/socom:__pkg__"],
    deps = [
        "//score/socom",
        "//score/socom:mock",
        "//score/socom/test/framework:socom_test_framework",
        "@googletest//:gtest",
        "@score_baselibs//score/language/futurecpp",
    ],
)
