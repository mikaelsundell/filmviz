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

std::string
RuntimeProfiles::fingerprint(const std::string& resources, const std::string& negative_id, const std::string& print_id)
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

        const auto n = digest(negative(resources, negative_id));
        const auto p = print_id == "none" ? std::string("none") : digest(print(resources, print_id));

        if (n.empty() || p.empty())
            return {};

        return "native-policy-2:" + n + ":" + p + ":" + ProfileInventory::policy_fingerprint(resources);
    } catch (const std::exception&) {
        return {};
    }
}
