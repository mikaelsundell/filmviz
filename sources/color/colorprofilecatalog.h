// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file colorprofilecatalog.h
 * @brief Describes input and output colour-space choices for application interfaces.
 */
#include <string>
#include <vector>

/**
 * @class ColorProfileCatalog
 * @brief UI metadata only: pairs select existing OCIO transforms, never compose new ones.
 */
class ColorProfileCatalog {
public:
    /**
     * @brief UI colour-space/transfer pairing and its matching OCIO profile indices.
     */
    struct Entry {
        std::string color_space;
        std::string transfer_function;
        std::string profile;
        int profile_index;
        std::vector<int> equivalent_indices;
    };

    /**
     * @brief Alphabetical by color space, then transfer function (case-insensitive).
     * profile_index and equivalent_indices retain the underlying config ordering.
     */
    static std::vector<Entry> profiles(bool output, const std::string& resources = "");

    /**
     * @brief Returns the distinct colour-space labels represented by the supplied entries.
     */
    static std::vector<std::string> color_spaces(const std::vector<Entry>& entries);

    /**
     * @brief Finds an entry matching the profile index; returns null when none matches.
     */
    static const Entry* find(const std::vector<Entry>& entries, int profile_index);

    /**
     * @brief Resolves a UI colour-space/transfer pairing to an OCIO profile name.
     *
     * @throws std::invalid_argument If the pairing has no configured profile.
     */
    static std::string resolve(bool output, const std::string& color_space, const std::string& transfer_function,
                               const std::string& resources = "");
};
