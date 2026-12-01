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

load("@rules_cc//cc:defs.bzl", "cc_test")

cc_test(
    name = "socom_stress_test",
    size = "small",
    srcs = [
        "client_multi_threading_test.cpp",
        "connection_multi_threading_test.cpp",
        "runtime_multi_threading_test.cpp",
    ],
    data = ["tsan.supp"],
    env = {
        "TSAN_OPTIONS": "halt_on_error=1 suppressions=$(location tsan.supp)",
    },
    linkstatic = True,
    tags = ["component"],
    visibility = ["//score/socom:__subpackages__"],
    deps = [
        "//score/socom",
        "//score/socom/test/framework:socom_test_framework",
        "@googletest//:gtest",
        "@googletest//:gtest_main",
    ],
)
