// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file profile_port_fixture.h
 * @brief Creates an isolated runtime resource tree for profile-port regression checks.
 */
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>

/**
 * @brief Numerical/backend fixture only. Its arbitrary reference coordinate is NOT
 * an exposure calibration for Tri-X and is never placed in production resources.
 */
struct ProfilePortFixture {
    std::filesystem::path root;

    /**
     * @brief Copies packaged profiles and overrides the isolated test policy reference.
     */
    explicit ProfilePortFixture(const std::filesystem::path& resources)
    {
        namespace fs = std::filesystem;
        root = fs::temp_directory_path()
               / ("filmviz-reversal-fixture-"
                  + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        fs::create_directories(root / "profiles");

        for (const auto* name : { "colorimetry", "spectral", "configs" }) {
            std::error_code error;

            fs::create_directory_symlink(fs::absolute(resources / name), root / name, error);

            if (error)
                fs::copy(resources / name, root / name, fs::copy_options::recursive);
        }

        fs::copy(resources / "profiles/native", root / "profiles/native", fs::copy_options::recursive);

        std::ifstream input(resources / "profiles/renderer-policies.json");
        auto policies = nlohmann::json::parse(input);
        // Rename this stock's selector only in the isolated fixture; its selector index is kept.
        for (auto& p : policies["policies"])
            if (p.at("stock") == "trix7266" && p.at("variant") == "standard")
                p["identifier"] = "fixture-reversal";

        std::ofstream(root / "profiles/renderer-policies.json") << policies.dump(2);
    }

    /**
     * @brief Removes the temporary resource tree without propagating cleanup errors.
     */
    ~ProfilePortFixture()
    {
        std::error_code error;
        std::filesystem::remove_all(root, error);
    }
};
