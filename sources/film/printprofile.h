// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file printprofile.h
 * @brief Exposes print-stock selections from the shared runtime inventory.
 */

#include <string>
#include <vector>

/**
 * @class PrintProfileCatalog
 * @brief Compatibility view of shared print-stock inventory and renderer readiness.
 */
class PrintProfileCatalog {
public:
    /**
     * @brief Inventory-backed stock/variant identity, render readiness and effect-availability metadata.
     */
    struct Profile {
        std::string identifier;
        std::string display_name;
        std::string asset;
        std::string variant;
        bool monochrome = false;
        bool reversal = false;
        bool renderable = false;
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
