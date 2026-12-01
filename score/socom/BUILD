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
load("@score_tooling//bazel/rules/rules_score:rules_score.bzl", "component", "unit")

cc_library(
    name = "socom",
    srcs = [
        "impl/client_connector_impl.cpp",
        "impl/client_connector_impl.h",
        "impl/endpoint.h",
        "impl/error.cpp",
        "impl/messages.h",
        "impl/method.cpp",
        "impl/payload.cpp",
        "impl/runtime.cpp",
        "impl/runtime_impl.cpp",
        "impl/runtime_impl.h",
        "impl/runtime_registration.h",
        "impl/server_connector_impl.cpp",
        "impl/server_connector_impl.h",
        "impl/service_identifier.cpp",
        "impl/service_identifier.h",
        "impl/service_interface_definition.cpp",
        "impl/temporary_thread_id_add.cpp",
        "impl/temporary_thread_id_add.h",
    ],
    hdrs = [
        "client_connector.h",
        "error.h",
        "event.h",
        "final_action.h",
        "method.h",
        "payload.h",
        "reference_token.h",
        "runtime.h",
        "server_connector.h",
        "service_interface_definition.h",
        "service_interface_identifier.h",
    ],
    defines = [
        "WITH_SOCOM_DEADLOCK_DETECTION=1",
    ],
    implementation_deps = [
        "@score_baselibs//score/mw/log",
    ],
    visibility = ["//visibility:public"],
    deps = [
        "@score_baselibs//score/language/futurecpp",
        "@score_baselibs//score/result",
        "@score_baselibs//score/scope_exit",
        "@score_baselibs//score/utils/string_registry",
        "@score_baselibs//score/utils/string_registry:registry_string_view",
    ],
)

cc_library(
    name = "mock",
    testonly = True,
    hdrs = [
        "mock/score/socom/callback_mocks.h",
        "mock/score/socom/client_connector_mock.h",
        "mock/score/socom/move_only_function_mock.h",
        "mock/score/socom/runtime_mock.h",
        "mock/score/socom/server_connector_mock.h",
    ],
    strip_include_prefix = "mock",
    visibility = ["//visibility:public"],
    deps = [
        ":socom",
        "@googletest//:gtest_for_library",
    ],
)

unit(
    name = "socom_unit",
    design_name = "socom",
    maturity = "development",
    scope = ["//score/socom:__subpackages__"],
    target_compatible_with = ["@platforms//os:linux"],
    test_specs = [],
    tests = ["//score/socom/test/unit:socom_test_linux"],
    unit_design = ["//score/socom/dependability:socom_unit_design"],
    visibility = ["//score/someip_gateway/dependability:__subpackages__"],
    implementation = [":socom"],
)

component(
    name = "socom_component",
    components = [":socom_unit"],
    design_name = "CompSocom",
    requirements = [
        "//score/socom/requirements/component_requirements:component_requirements",
        "//score/someip_gateway/dependability/requirements/feature_requirements:feature_requirements_someip_gateway",
    ],
    tags = ["manual"],
    target_compatible_with = ["@platforms//os:linux"],
    test_case_coverage_lock = "test_case_coverage.lock.yaml",
    tests = [],
    visibility = ["//score/someip_gateway/dependability:__subpackages__"],
)
