// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file profileinventory.h
 * @brief Discovers packaged stocks and combines variants with renderer readiness.
 */
#include "compactprofileadapter.h"
#include <limits>
#include <string>
#include <vector>

/**
 * @class ProfileInventory
 * @brief One inventory for all interfaces. Measurements and renderer policy remain separate.
 */
class ProfileInventory {
public:
    /**
     * @brief Declared development variant, renderer selection and availability qualifications.
     */
    struct Variant {
        std::string id, identifier, label, reason;
        bool renderable = false;
        bool approximate = false;
        bool grain_available = false;
        bool mtf_available = false;
        std::string exposure_reference;
        int selector_index = -1;
        float zero_stop_log_exposure = std::numeric_limits<float>::quiet_NaN();
        CompactProfileSelection selection;
    };

    /**
     * @brief Packaged stock identity and its declared development variants.
     */
    struct Stock {
        std::string id, name, asset, function, image_type, source_status;
        std::vector<Variant> variants;

        /**
         * @brief Reports whether at least one declared variant is supported for rendering.
         */
        bool renderable() const;

        /**
         * @brief Returns the stock label used by inventory consumers.
         */
        std::string display_name() const;

        /**
         * @brief Returns the stock's renderer-readiness explanation.
         */
        std::string reason() const;
    };

    /**
     * @brief Resolves the runtime resource directory used by inventory discovery.
     */
    static std::string resource_directory(const std::string& resources = "");

    /**
     * @brief Returns the inventory revision for the selected resource directory.
     */
    static std::string revision(const std::string& resources = "");

    /**
     * @brief Returns a fingerprint of the installed renderer policies.
     */
    static std::string policy_fingerprint(const std::string& resources);

    /**
     * @brief Returns the shared catalogue of packaged stocks and declared variants.
     */
    static const std::vector<Stock>& catalog(const std::string& resources = "");

    /**
     * @brief Returns a copy of the shared stock catalogue.
     */
    static std::vector<Stock> load(const std::string& resources) { return catalog(resources); }

    /**
     * @brief Returns the camera or printing stock subset in alphabetical display order.
     */
    static std::vector<Stock> stocks(const std::string& resources, bool printing);

    /**
     * @brief Resolves an identifier and variant to a supported runtime selection.
     */
    static CompactProfileSelection selection(const std::string& resources, const std::string& identifier,
                                             bool printing);
};
