// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file filmcolorresponse.h
 * @brief Shapes negative dye coordinates with empirical colour-separation controls.
 */

#include "filmdata.h"

/**
 * @class FilmColorResponse
 * @brief Empirical negative-density colour shaping. The model projects calibrated
 * spectral-dye coordinates onto the stock's neutral axis, progressively
 * compresses chromatic differences, protects the warm mid-density direction
 * and adds chroma-weighted density depth. It is an explicit look control, not
 * a claimed reconstruction of interimage chemistry. Its internal amount zero
 * is a strict calibrated bypass; public interfaces expose the signed trim
 * mapped by amount_from_trim().
 */
class FilmColorResponse {
public:
    static constexpr float minimum_trim = -4.0f;
    static constexpr float standard_trim = 0.0f;
    static constexpr float maximum_trim = 4.0f;
    static constexpr float standard_amount = 1.5f;
    static constexpr float minimum_color_depth = -1.0f;
    static constexpr float standard_color_depth = 1.0f;
    static constexpr float maximum_color_depth = 2.0f;

    /**
     * @brief Experimental look parameters. Defaults preserve the accepted response.
     */
    struct Tuning {
        float response_amount = 1.0f;
        float chroma_compression = 0.22f;
        float chroma_knee = 0.5f;
        float density_center = 1.25f;
        float density_width = 1.0f;
        float warm_protection = 0.5f;
        float warm_hue_center = 0.0f;
        float warm_hue_width = 1.0f;
        float warm_hue_shift = 0.0f;

        /**
         * @brief Compares all state contributing to the render/cache identity.
         */
        bool operator==(const Tuning& other) const;
    };

    /**
     * @brief Checks that tuning parameters are finite and within the model's accepted ranges.
     */
    static bool valid_tuning(const Tuning& tuning);

    /**
     * @brief Empirical separation, density-depth and tuning controls for negative colour shaping.
     */
    struct Settings {
        float amount = 0.0f;
        float density_depth = 0.08f;
        float color_depth = standard_color_depth;
        Tuning tuning;
    };

    /**
     * @brief Constructs the FilmColorResponse instance from the supplied configuration.
     */
    FilmColorResponse(const FilmDensity& minimum_coordinate, const FilmDensity& neutral_reference_coordinate);

    /**
     * @brief Reports whether the neutral-axis reference is usable for colour shaping.
     */
    bool valid() const;

    /**
     * @brief Maps the signed public separation trim to the model's internal shaping amount.
     */
    static float amount_from_trim(float trim);

    /**
     * @brief Shapes calibrated dye coordinates relative to the stock's neutral reference axis.
     */
    FilmDensity apply(const FilmDensity& coordinate, const Settings& settings) const;

private:
    FilmDensity minimum_;
    FilmDensity increment_;
    bool valid_ = false;
};
