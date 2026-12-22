// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file filmvizofxcache.h
 * @brief Names, serializes and validates cached OFX colour-transform data.
 */

#include "filmcolorresponse.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

/**
 * @brief Stock fingerprints, encodings and pointwise controls identifying a cached colour transform.
 */
struct FilmvizOfxTransformKey {
    std::string negative_profile;
    std::string print_profile;
    std::string profile_fingerprint;
    int input_profile = 0;
    int output_profile = 1;
    int lut_size = 33;

    float push_pull_stops = 0.0f;
    float color_density = 0.0f;
    float color_depth = FilmColorResponse::standard_color_depth;
    FilmColorResponse::Tuning color_response;
    float negative_flash_percent = 0.0f;
    float print_flash_percent = 0.0f;
    float middle_gray = 0.18f;
    float printer_temperature = 3200.0f;
    float negative_bleach_bypass = 0.0f;
    float print_bleach_bypass = 0.0f;
    float printer_light_red = 25.0f;
    float printer_light_green = 25.0f;
    float printer_light_blue = 25.0f;
    float printer_light_master = 0.0f;

    /**
     * @brief Compares all state contributing to the render/cache identity.
     */
    bool operator==(const FilmvizOfxTransformKey& other) const;
};

/**
 * @brief Three-component colour or exposure value stored at a cached lattice node.
 */
using FilmvizOfxCachedRGB = std::array<float, 3>;

/**
 * @brief Six grain sigmas followed by two 3 by 3 downstream log-output Jacobians.
 */
using FilmvizOfxCachedGrain = std::array<float, 24>;  // Sigmas + downstream log-output Jacobians.

/**
 * @brief Serialized colour, grain-response and optional negative-exposure LUT data.
 */
struct FilmvizOfxPrebakedData {
    int lut_size = 0;
    std::vector<FilmvizOfxCachedRGB> color_lut;
    std::vector<FilmvizOfxCachedGrain> grain_field;
    std::vector<FilmvizOfxCachedRGB> negative_exposure_lut;
    std::array<float, 3> development_log_min = { { 0.0f, 0.0f, 0.0f } };
    std::array<float, 3> development_log_max = { { 1.0f, 1.0f, 1.0f } };
};

/**
 * @brief Returns the deterministic hash of a complete transform cache key.
 */
std::uint64_t
filmviz_ofx_transform_hash(const FilmvizOfxTransformKey& key);

/**
 * @brief Returns the stable cache name derived from a transform key.
 */
std::string
filmviz_ofx_transform_name(const FilmvizOfxTransformKey& key);

/**
 * @brief Builds the cache filename for a transform key inside the supplied directory.
 */
std::string
filmviz_ofx_prebaked_filename(const std::string& directory, const FilmvizOfxTransformKey& key);

/**
 * @brief Loads cached transform data and validates it against the requested key.
 *
 * @return False with an explanatory error when loading or validation fails.
 */
bool
filmviz_ofx_load_prebaked(const std::string& filename, const FilmvizOfxTransformKey& key, FilmvizOfxPrebakedData& data,
                          std::string& error);

/**
 * @brief Writes transform cache data together with its identifying key.
 *
 * @return False with an explanatory error when serialization or file I/O fails.
 */
bool
filmviz_ofx_save_prebaked(const std::string& filename, const FilmvizOfxTransformKey& key,
                          const FilmvizOfxPrebakedData& data, std::string& error);
