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

load("@score_tooling//bazel/rules/rules_score:rules_score.bzl", "dependable_element")

dependable_element(
    name = "someip_gateway",
    architectural_design = ["//score/someip_gateway/dependability/architectural_design:software_architectural_design"],
    components = [
        "//score/gateway_ipc_binding:gateway_ipc_binding_component",
        "//score/socom:socom_component",
    ],
    dependability_analysis = [],
    integrity_level = "B",
    maturity = "development",
    requirements = [
        "//score/dependability/assumed_system:assumed_system_requirements",
        "//score/someip_gateway/dependability/requirements/feature_requirements:feature_requirements_someip_gateway",
    ],
    target_compatible_with = ["@platforms//os:linux"],
    tests = [],
    visibility = ["//visibility:public"],
    deps = [
        "//score/mw/com/dependability:mw_com",
        "//third_party/score_baselibs:analysis_tracing",
        "//third_party/score_baselibs:bitmanipulation",
        "//third_party/score_baselibs:compiler_warnings",
        "//third_party/score_baselibs:concurrency",
        "//third_party/score_baselibs:containers",
        "//third_party/score_baselibs:filesystem",
        "//third_party/score_baselibs:futurecpp",
        "//third_party/score_baselibs:json",
        "//third_party/score_baselibs:memory",
        "//third_party/score_baselibs:mw_log",
        "//third_party/score_baselibs:os",
        "//third_party/score_baselibs:result",
        "//third_party/score_baselibs:safecpp",
        "//third_party/score_baselibs:scope_exit",
        "//third_party/score_baselibs:static_reflection_with_serialization",
        "//third_party/score_baselibs:string_manipulation",
        "//third_party/score_baselibs:utils",
    ],
)
