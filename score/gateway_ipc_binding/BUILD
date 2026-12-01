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

load("@rules_cc//cc:defs.bzl", "cc_library")
load("@score_tooling//bazel/rules/rules_score:rules_score.bzl", "component", "unit")

cc_library(
    name = "gateway_ipc_binding_mw_com",
    srcs = [
        "impl/consumer_service_binding.cpp",
        "impl/consumer_service_binding.h",
        "impl/error.cpp",
        "impl/fixed_size_container.cpp",
        "impl/gateway_ipc_binding_mw_com.cpp",
        "impl/provider_service_binding.cpp",
        "impl/provider_service_binding.h",
        "impl/sample_layout.cpp",
        "impl/sample_layout.h",
        "impl/service_binding.cpp",
        "impl/service_binding.h",
        "impl/someipd_service.h",
        "impl/someipd_service_binding.cpp",
        "impl/someipd_service_binding.h",
    ],
    hdrs = [
        "error.h",
        "fixed_size_container.h",
        "gateway_ipc_binding_client.h",
        "gateway_ipc_binding_mw_com.h",
        "gateway_ipc_binding_server.h",
    ],
    implementation_deps = [
        "//score/mw/com",
        "@score_baselibs//score/concurrency:executor",
        "@score_baselibs//score/concurrency:thread_pool",
        "@score_baselibs//score/json",
        "@score_baselibs//score/mw/log",
    ],
    visibility = ["//visibility:public"],
    deps = [
        "//score/socom",
        "@score_baselibs//score/language/futurecpp",
        "@score_baselibs//score/result",
    ],
)

cc_library(
    name = "gateway_ipc_binding_mw_com_impl_headers",
    testonly = True,
    hdrs = [
        "impl/consumer_service_binding.h",
        "impl/provider_service_binding.h",
        "impl/sample_layout.h",
        "impl/service_binding.h",
        "impl/someipd_service.h",
        "impl/someipd_service_binding.h",
    ],
    visibility = ["//score/gateway_ipc_binding/test:__subpackages__"],
    deps = [
        ":gateway_ipc_binding_mw_com",
        "//score/mw/com",
        "@score_baselibs//score/concurrency:executor",
    ],
)

unit(
    name = "gateway_ipc_binding_mw_com_unit",
    design_name = "gateway_ipc_binding_mw_com",
    maturity = "development",
    scope = ["//score/gateway_ipc_binding:__subpackages__"],
    target_compatible_with = ["@platforms//os:linux"],
    test_specs = [],
    tests = [
        "//score/gateway_ipc_binding/test/unit:consumer_service_binding_test_linux",
        "//score/gateway_ipc_binding/test/unit:error_test_linux",
        "//score/gateway_ipc_binding/test/unit:fixed_size_container_test_linux",
        "//score/gateway_ipc_binding/test/unit:gateway_ipc_binding_mw_com_test_linux",
        "//score/gateway_ipc_binding/test/unit:provider_service_binding_test_linux",
        "//score/gateway_ipc_binding/test/unit:sample_layout_test_linux",
        "//score/gateway_ipc_binding/test/unit:service_binding_test_linux",
        "//score/gateway_ipc_binding/test/unit:someipd_service_binding_test_linux",
    ],
    unit_design = ["//score/gateway_ipc_binding/dependability:gateway_ipc_binding_mw_com_unit_design"],
    visibility = ["//score/someip_gateway/dependability:__subpackages__"],
    implementation = [":gateway_ipc_binding_mw_com"],
)

component(
    name = "gateway_ipc_binding_component",
    components = [":gateway_ipc_binding_mw_com_unit"],
    design_name = "CompGatewayIpcBinding",
    requirements = [
        "//score/gateway_ipc_binding/requirements/component_requirements:component_requirements",
        "//score/someip_gateway/dependability/requirements/feature_requirements:feature_requirements_someip_gateway",
    ],
    tags = ["manual"],
    target_compatible_with = ["@platforms//os:linux"],
    test_case_coverage_lock = "test_case_coverage.lock.yaml",
    tests = [],
    visibility = ["//score/someip_gateway/dependability:__subpackages__"],
)
