// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file filmformat.h
 * @brief Maps film-format presets to physical active-image widths.
 */

#include <string>
#include <vector>

/**
 * @class FilmFormatCatalog
 * @brief Physical active-image widths used to map measured cycles/mm responses into
 * image-pixel frequencies. Exact camera apertures and crops vary, so every
 * preset resolves to a shared physical width and Custom remains available.
 */
class FilmFormatCatalog {
public:
    /**
     * @brief Stable format identifier, display name and active-image width in millimetres.
     */
    struct Format {
        std::string identifier;
        std::string display_name;
        float image_width_mm = 0.0f;
    };

    /**
     * @brief Returns the supported physical image-width presets.
     */
    static const std::vector<Format>& formats();

    /**
     * @brief Finds a physical format by identifier; returns null when it is unknown.
     */
    static const Format* find(const std::string& identifier);

    /**
     * @brief Returns the default physical image-width preset.
     */
    static const Format& default_format();
};
