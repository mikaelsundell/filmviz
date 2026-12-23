// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file negativeprofile.h
 * @brief Exposes camera-stock selections from the shared runtime inventory.
 */

#include <string>
#include <vector>

/**
 * @class NegativeProfileCatalog
 * @brief Compatibility view of the shared camera-stock inventory, including renderer
 * readiness. Stock identities and development variants are not compiled here.
 */
class NegativeProfileCatalog {
public:
    /**
     * @brief Inventory-backed stock/variant identity, render readiness and effect-availability metadata.
     */
    struct Profile {
        std::string identifier;
        std::string display_name;
        std::string asset;
        std::string variant;
        float zero_stop_log_exposure;
        bool monochrome = false;
        bool reversal = false;
        bool renderable = false;
        bool approximate = false;
        bool requires_print = false;
        bool grain_available = false;
        bool mtf_available = false;
        std::string exposure_reference;
        std::string reason, development_label;
        int selector_index = -1;
    };

    /**
     * @brief Returns stock/variant selections derived from the shared installed inventory.
     */
    static const std::vector<Profile>& profiles(const std::string& resources = "");

    /**
     * @brief Finds a stock/variant by identifier; returns null when no selection matches.
     */
    static const Profile* find(const std::string& identifier, const std::string& resources = "");

    /**
     * @brief Returns the default stock selection from the installed inventory.
     */
    static const Profile& default_profile(const std::string& resources = "");
};
