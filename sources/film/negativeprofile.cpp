// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "negativeprofile.h"
#include "profileinventory.h"
#include <algorithm>
#include <map>
#include <mutex>
#include <stdexcept>

// Compatibility API view; identities, variants and policies come from the shared inventory.
const std::vector<NegativeProfileCatalog::Profile>&
NegativeProfileCatalog::profiles(const std::string& resources)
{
    static std::mutex mutex;
    static std::map<std::string, std::vector<Profile>> snapshots;
    const auto key = ProfileInventory::revision(resources);
    const std::lock_guard<std::mutex> guard(mutex);
    const auto found = snapshots.find(key);

    if (found != snapshots.end())
        return found->second;

    std::vector<Profile> result;

    for (const auto& stock : ProfileInventory::stocks(resources, false))
        for (const auto& variant : stock.variants) {
            Profile profile;

            profile.identifier = variant.identifier;
            profile.display_name = stock.display_name() + " (" + variant.label + ")";
            profile.asset = stock.asset;
            profile.variant = variant.id;
            profile.monochrome = stock.image_type == "monochrome";
            profile.reversal = stock.function == "reversal";
            profile.renderable = variant.renderable;
            profile.approximate = variant.approximate;
            profile.requires_print = variant.selection.requires_print;
            profile.grain_available = variant.grain_available;
            profile.mtf_available = variant.mtf_available;
            profile.exposure_reference = variant.exposure_reference;
            profile.reason = variant.reason;
            profile.development_label = variant.label;
            profile.selector_index = variant.selector_index;
            profile.zero_stop_log_exposure = variant.zero_stop_log_exposure;
            result.push_back(std::move(profile));
        }

    std::stable_sort(result.begin(), result.end(), [](const Profile& a, const Profile& b) {
        return (a.selector_index < 0 ? 1000000 : a.selector_index)
               < (b.selector_index < 0 ? 1000000 : b.selector_index);
    });

    return snapshots.emplace(key, std::move(result)).first->second;
}

const NegativeProfileCatalog::Profile*
NegativeProfileCatalog::find(const std::string& identifier, const std::string& resources)
{
    const auto& entries = profiles(resources);

    if (identifier.empty())
        return entries.empty() ? nullptr : &entries.front();

    const auto found = std::find_if(entries.begin(), entries.end(),
                                    [&](const Profile& p) { return p.identifier == identifier; });

    return found == entries.end() ? nullptr : &*found;
}

const NegativeProfileCatalog::Profile&
NegativeProfileCatalog::default_profile(const std::string& resources)
{
    const auto& entries = profiles(resources);

    if (entries.empty() || !entries.front().renderable)
        throw std::runtime_error("No default renderer profile in inventory");

    return entries.front();
}
