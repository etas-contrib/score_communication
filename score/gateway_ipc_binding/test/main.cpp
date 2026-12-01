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

#include "score/filesystem/path.h"
#include "score/mw/com/runtime.h"
#include "score/mw/com/runtime_configuration.h"

#include <gtest/gtest.h>
#include <score/span.hpp>

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

namespace
{

bool SetSignalHandler(const int signal_number, void (*const handler)(int))
{
    struct sigaction sa{};
    sa.sa_handler = handler;
    const auto rc = sigaction(signal_number, &sa, nullptr);
    if (rc != 0)
    {
        std::cerr << "Failed to set signal handler for " << signal_number << ": " << std::strerror(errno) << '\n';
        return false;
    }
    return true;
}

std::optional<std::string> ParseManifestPath(int& argc, char** const argv)
{
    std::string manifest{};
    const auto arg_count = static_cast<std::size_t>(argc);
    const score::cpp::span<char*> args{argv, arg_count + 1U};
    std::size_t write_index{1U};
    for (std::size_t read_index{1U}; read_index < arg_count; ++read_index)
    {
        if (std::string_view{args[read_index]} != "--mw-com-config")
        {
            args[write_index] = args[read_index];
            ++write_index;
            continue;
        }
        if (((read_index + 1U) >= arg_count) || (std::string_view{args[read_index + 1U]}.empty()))
        {
            std::cerr << "--mw-com-config requires a path\n";
            return std::nullopt;
        }
        if (!manifest.empty())
        {
            std::cerr << "--mw-com-config may only be specified once\n";
            return std::nullopt;
        }
        manifest = args[read_index + 1U];
        ++read_index;
    }
    argc = static_cast<int>(write_index);
    args[write_index] = nullptr;

    if (manifest.empty())
    {
        const char* const configured_manifest = std::getenv("SCORE_MW_COM_CONFIG");
        if (configured_manifest != nullptr)
        {
            manifest = configured_manifest;
        }
    }
    if (manifest.empty())
    {
        std::cerr << "Missing required argument --mw-com-config <path>\n";
        return std::nullopt;
    }
    // Google Test's threadsafe death tests re-exec without the custom config argument.
    if (setenv("SCORE_MW_COM_CONFIG", manifest.c_str(), 1) != 0)
    {
        std::cerr << "Failed to preserve the mw::com test configuration\n";
        return std::nullopt;
    }
    return manifest;
}

}  // namespace

int main(int argc, char** argv)
{
    // communication message_passing does not use MSG_NOSIGNAL, so we need to ignore SIGPIPE
    // globally in tests to avoid crashes when writing to closed sockets.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-cstyle-cast): SIG_IGN is a POSIX macro
    if (!SetSignalHandler(SIGPIPE, SIG_IGN))
    {
        return EXIT_FAILURE;
    }

    const auto manifest = ParseManifestPath(argc, argv);
    if (!manifest.has_value())
    {
        return EXIT_FAILURE;
    }
    score::mw::com::runtime::InitializeRuntime(
        score::mw::com::runtime::RuntimeConfiguration{score::filesystem::Path{*manifest}});

    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
