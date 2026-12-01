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
load("//quality/unit_testing:unit_testing.bzl", "cc_unit_test")

cc_library(
    name = "mw_com_mocks",
    testonly = True,
    hdrs = ["mw_com_mocks.h"],
    deps = [
        "//score/mw/com",
        "@googletest//:gtest_for_library",
        "@score_baselibs//score/language/futurecpp",
        "@score_baselibs//score/memory:data_type_size_info",
        "@score_baselibs//score/result",
    ],
)

cc_library(
    name = "mw_com_test_fixture",
    testonly = True,
    hdrs = ["mw_com_test_fixture.h"],
    deps = [
        ":mw_com_mocks",
        "//score/mw/com",
        "//score/socom",
        "//score/socom:mock",
        "@googletest//:gtest_for_library",
        "@score_baselibs//score/language/futurecpp",
        "@score_baselibs//score/result",
    ],
)

cc_library(
    name = "ipc_binding_test_fixture",
    testonly = True,
    hdrs = ["ipc_binding_test_fixture.h"],
    deps = [
        ":mw_com_mocks",
        ":mw_com_test_fixture",
        "//score/gateway_ipc_binding:gateway_ipc_binding_mw_com",
        "//score/gateway_ipc_binding:gateway_ipc_binding_mw_com_impl_headers",
        "//score/mw/com",
        "//score/socom",
        "//score/socom:mock",
        "@googletest//:gtest_for_library",
        "@score_baselibs//score/concurrency:thread_pool",
        "@score_baselibs//score/filesystem",
        "@score_baselibs//score/result",
    ],
)

cc_unit_test(
    name = "error_test",
    srcs = ["error_test.cpp"],
    linkstatic = True,
    visibility = ["//score/gateway_ipc_binding:__pkg__"],
    deps = [
        "//score/gateway_ipc_binding:gateway_ipc_binding_mw_com",
        "@googletest//:gtest",
        "@score_baselibs//score/result",
    ],
)

cc_unit_test(
    name = "fixed_size_container_test",
    srcs = ["fixed_size_container_test.cpp"],
    linkstatic = True,
    visibility = ["//score/gateway_ipc_binding:__pkg__"],
    deps = [
        "//score/gateway_ipc_binding:gateway_ipc_binding_mw_com",
        "@googletest//:gtest",
    ],
)

cc_unit_test(
    name = "sample_layout_test",
    srcs = ["sample_layout_test.cpp"],
    linkstatic = True,
    visibility = ["//score/gateway_ipc_binding:__pkg__"],
    deps = [
        "//score/gateway_ipc_binding:gateway_ipc_binding_mw_com",
        "//score/gateway_ipc_binding:gateway_ipc_binding_mw_com_impl_headers",
        "@googletest//:gtest",
    ],
)

cc_unit_test(
    name = "service_binding_test",
    srcs = ["service_binding_test.cpp"],
    linkstatic = True,
    visibility = ["//score/gateway_ipc_binding:__pkg__"],
    deps = [
        ":ipc_binding_test_fixture",
        "//score/gateway_ipc_binding:gateway_ipc_binding_mw_com",
        "//score/gateway_ipc_binding:gateway_ipc_binding_mw_com_impl_headers",
        "//score/mw/com",
        "//score/socom",
        "@googletest//:gtest",
        "@score_baselibs//score/memory:data_type_size_info",
        "@score_baselibs//score/result",
    ],
)

cc_unit_test(
    name = "someipd_service_binding_test",
    srcs = ["someipd_service_binding_test.cpp"],
    linkstatic = True,
    visibility = ["//score/gateway_ipc_binding:__pkg__"],
    deps = [
        ":ipc_binding_test_fixture",
        "//score/gateway_ipc_binding:gateway_ipc_binding_mw_com",
        "//score/gateway_ipc_binding:gateway_ipc_binding_mw_com_impl_headers",
        "//score/mw/com",
        "@googletest//:gtest",
        "@score_baselibs//score/result",
    ],
)

cc_unit_test(
    name = "consumer_service_binding_test",
    srcs = ["consumer_service_binding_test.cpp"],
    linkstatic = True,
    visibility = ["//score/gateway_ipc_binding:__pkg__"],
    deps = [
        ":ipc_binding_test_fixture",
        "//score/gateway_ipc_binding:gateway_ipc_binding_mw_com",
        "//score/gateway_ipc_binding:gateway_ipc_binding_mw_com_impl_headers",
        "//score/mw/com",
        "//score/socom",
        "//score/socom:mock",
        "@googletest//:gtest",
        "@score_baselibs//score/memory:data_type_size_info",
        "@score_baselibs//score/result",
    ],
)

cc_unit_test(
    name = "provider_service_binding_test",
    srcs = ["provider_service_binding_test.cpp"],
    linkstatic = True,
    visibility = ["//score/gateway_ipc_binding:__pkg__"],
    deps = [
        ":ipc_binding_test_fixture",
        ":mw_com_mocks",
        "//score/gateway_ipc_binding:gateway_ipc_binding_mw_com",
        "//score/gateway_ipc_binding:gateway_ipc_binding_mw_com_impl_headers",
        "//score/mw/com",
        "//score/socom",
        "//score/socom:mock",
        "@googletest//:gtest",
        "@score_baselibs//score/memory:data_type_size_info",
        "@score_baselibs//score/result",
    ],
)

cc_unit_test(
    name = "gateway_ipc_binding_mw_com_test",
    srcs = ["gateway_ipc_binding_mw_com_test.cpp"],
    linkstatic = True,
    visibility = ["//score/gateway_ipc_binding:__pkg__"],
    deps = [
        ":ipc_binding_test_fixture",
        "//score/gateway_ipc_binding:gateway_ipc_binding_mw_com",
        "//score/gateway_ipc_binding:gateway_ipc_binding_mw_com_impl_headers",
        "//score/mw/com",
        "@googletest//:gtest",
        "@score_baselibs//score/language/futurecpp",
        "@score_baselibs//score/memory:data_type_size_info",
        "@score_baselibs//score/result",
    ],
)
