// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file runtimeprofiles.h
 * @brief Resolves runtime stock selections, fingerprints and spatial-response data.
 */
#include "compactprofileadapter.h"

class SpatialResponseModel;

/**
 * @class RuntimeProfiles
 * @brief Resolves runtime stock selections, fingerprints and spatial-response data.
 */
class RuntimeProfiles {
public:
    /**
     * @brief Returns the runtime identity used to invalidate stock-dependent render data.
     */
    static std::string fingerprint(const std::string& resources, const std::string& negative, const std::string& print);

    /**
     * @brief Resolves a camera-stock identifier into its runtime package selection.
     */
    static CompactProfileSelection negative(const std::string& resources, const std::string& identifier);

    /**
     * @brief Resolves a print-stock identifier into its runtime package selection.
     */
    static CompactProfileSelection print(const std::string& resources, const std::string& identifier);

    /**
     * @brief Initializes measured spatial response for the selected negative and print stocks.
     */
    static bool spatial_response(const std::string& resources, const std::string& negative, const std::string& print,
                                 SpatialResponseModel& model);
};
