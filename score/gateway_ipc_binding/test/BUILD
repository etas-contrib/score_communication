# *******************************************************************************
# Copyright (c) 2026 Contributors to the Eclipse Foundation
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
load("@score_baselibs//score/language/safecpp:toolchain_features.bzl", "COMPILER_WARNING_FEATURES")
load("//bazel/tools:json_schema_validator.bzl", "validate_json_schema_test")

cc_test(
    name = "gateway_ipc_binding_test",
    size = "medium",
    srcs = [
        "bidirectional_int_test.cpp",
        "gateway_ipc_binding_mw_com_test.cpp",
        "main.cpp",
        "many_services_int_test.cpp",
        "test_constants.h",
        "test_fixtures.h",
        "util.cpp",
        "util.h",
    ],
    args = [
        "--mw-com-config",
        "$(rootpath mw_com_config.json)",
    ],
    data = [
        "mw_com_config.json",
        "tsan.supp",
    ],
    env = {
        "TSAN_OPTIONS": "halt_on_error=1 suppressions=$(location tsan.supp)",
    },
    features = COMPILER_WARNING_FEATURES,
    linkstatic = True,
    tags = [
        "block-network",
        "component",
    ],
    target_compatible_with = ["@platforms//os:linux"],
    deps = [
        "//score/gateway_ipc_binding:gateway_ipc_binding_mw_com",
        "//score/gateway_ipc_binding:gateway_ipc_binding_mw_com_impl_headers",
        "//score/mw/com",
        "//score/socom",
        "//score/socom:mock",
        "@googletest//:gtest",
        "@score_baselibs//score/filesystem",
        "@score_baselibs//score/language/futurecpp",
        "@score_baselibs//score/mw/log:backend_stub_testutil",
    ],
)

validate_json_schema_test(
    name = "mw_com_config_schema_valid",
    size = "small",
    json = "mw_com_config.json",
    schema = "//score/mw/com:config_schema",
    tags = ["lint"],
    target_compatible_with = ["@platforms//os:linux"],
)
