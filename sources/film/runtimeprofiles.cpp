// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "runtimeprofiles.h"
#include "negativeprofile.h"
#include "printprofile.h"
#include "profileinventory.h"
#include "spatialresponsemodel.h"
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <nlohmann/json.hpp>
#include <stdexcept>

CompactProfileSelection
RuntimeProfiles::negative(const std::string& resources, const std::string& identifier)
{
    return ProfileInventory::selection(resources, identifier, false);
}

CompactProfileSelection
RuntimeProfiles::print(const std::string& resources, const std::string& identifier)
{
    return ProfileInventory::selection(resources, identifier, true);
}

bool
RuntimeProfiles::spatial_response(const std::string& resources, const std::string& negative_id,
                                  const std::string& print_id, SpatialResponseModel& model)
{
    try {
        CompactProfileAdapter::Data negative_data, print_data;
        std::string error;

        if (!CompactProfileAdapter::prepare(negative(resources, negative_id), CompactProfileAdapter::Stage::Negative,
                                            380, 700, 5, negative_data, error))
            return false;

        if (print_id != "none"
            && !CompactProfileAdapter::prepare(print(resources, print_id), CompactProfileAdapter::Stage::Print, 380,
                                               700, 5, print_data, error))
            return false;

        return model.initialize(negative_data.mtf, print_data.mtf, print_id == "none");
    } catch (const std::exception&) {
        return false;
    }
}

namespace {

std::string
file_stamp(const std::filesystem::path& path)
{
    std::error_code error;

    if (!std::filesystem::is_regular_file(path, error))
        return "missing";

    const auto size = std::filesystem::file_size(path, error);

    if (error)
        return "unreadable";

    const auto time = std::filesystem::last_write_time(path, error);

    if (error)
        return "unreadable";

    return std::to_string(static_cast<long long>(time.time_since_epoch().count())) + ":" + std::to_string(size);
}

std::string
uncached_fingerprint(const std::string& resources, const CompactProfileSelection& negative_selection,
                     const CompactProfileSelection* print_selection)
{
    try {
        std::ifstream input(std::filesystem::path(resources) / "profiles/native/catalog.json");

        if (!input)
            return {};

        const auto catalog = nlohmann::json::parse(input);
        const auto digest = [&](const CompactProfileSelection& selected) {
            if (!std::filesystem::is_regular_file(selected.file))
                return std::string();

            const auto filename = std::filesystem::path(selected.file).filename().string();

            for (const auto& entry : catalog.at("profiles"))
                if (entry.at("asset") == filename)
                    return entry.at("asset_sha256").get<std::string>() + ":" + selected.variant;

            return std::string();
        };

        const auto n = digest(negative_selection);
        const auto p = print_selection ? digest(*print_selection) : std::string("none");

        if (n.empty() || p.empty())
            return {};

        return "native-policy-2:" + n + ":" + p + ":" + ProfileInventory::policy_fingerprint(resources);
    } catch (const std::exception&) {
        return {};
    }
}

}  // namespace

std::string
RuntimeProfiles::fingerprint(const std::string& resources, const std::string& negative_id, const std::string& print_id)
{
    // Renderers call this for every frame. Reuse the result while every file it
    // reads keeps its size and modification time; any change, including a
    // deleted package, recomputes it through the original uncached path.
    static std::mutex mutex;
    static std::map<std::string, std::string> results;

    try {
        const auto negative_selection = negative(resources, negative_id);
        const bool printed = print_id != "none";
        const auto print_selection = printed ? print(resources, print_id) : CompactProfileSelection();
        const auto root = std::filesystem::path(resources);
        const auto key = resources + '\n' + negative_id + '\n' + print_id + '\n'
                         + file_stamp(root / "profiles/native/catalog.json") + '\n'
                         + file_stamp(std::filesystem::path(ProfileInventory::resource_directory(resources))
                                      / "profiles/renderer-policies.json")
                         + '\n' + negative_selection.file + '\n' + file_stamp(negative_selection.file) + '\n'
                         + negative_selection.variant + '\n' + (printed ? print_selection.file : std::string()) + '\n'
                         + (printed ? file_stamp(print_selection.file) : std::string()) + '\n'
                         + (printed ? print_selection.variant : std::string());
        {
            const std::lock_guard<std::mutex> lock(mutex);
            const auto found = results.find(key);

            if (found != results.end())
                return found->second;
        }

        const auto result = uncached_fingerprint(resources, negative_selection, printed ? &print_selection : nullptr);

        if (!result.empty()) {
            const std::lock_guard<std::mutex> lock(mutex);

            if (results.size() > 256)
                results.clear();
            results.emplace(key, result);
        }

        return result;
    } catch (const std::exception&) {
        return {};
    }
}
