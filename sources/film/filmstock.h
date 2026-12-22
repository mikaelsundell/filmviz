// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file filmstock.h
 * @brief Stores negative sensitivity and characteristic curves from runtime profiles.
 */

#include "filmdata.h"

#include <cstddef>
#include <string>
#include <vector>


/**
 * @brief Worst-knot interpolation error and pass/fail diagnostics for one measured curve.
 */
struct CurveValidationResult {
    std::string name;

    std::size_t sample_count = 0;
    std::size_t worst_index = 0;

    float x = 0.0f;
    float expected = 0.0f;
    float sampled = 0.0f;
    float max_abs_error = 0.0f;

    bool passed = true;
};

/**
 * @class FilmStock
 * @brief Stores negative sensitivity and characteristic curves from runtime profiles.
 */
class FilmStock {
public:
    /**
     * @brief Creates an empty instance to be populated before use.
     */
    FilmStock() = default;

    /**
     * @brief Constructs the FilmStock instance from the supplied configuration.
     */
    explicit FilmStock(const std::string& name);

    /**
     * @brief Loads the selected negative stock from the runtime inventory.
     */
    bool load_profile(const std::string& resources, const std::string& identifier);

    /**
     * @brief Initializes the stock from typed sensitivity and characteristic curves.
     */
    bool initialize(const FilmSpectralSensitivity& sensitivity, const FilmCharacteristicCurves& characteristic);

    /**
     * @brief Reports whether the stock has usable sensitivity and characteristic data.
     */
    bool valid() const;

    /**
     * @brief Returns the stock display name.
     */
    const std::string& name() const;

    /**
     * @brief Returns the stock's red-, green- and blue-record spectral sensitivities.
     */
    const FilmSpectralSensitivity& sensitivity() const;

    /**
     * @brief Returns the stock's density-versus-log-exposure curves.
     */
    const FilmCharacteristicCurves& characteristic() const;

    /**
     * @brief Validate that SampledCurve::sample() reproduces every native knot.
     *
     * Because Filmviz currently uses piecewise-linear interpolation, every
     * source knot should be reproduced exactly apart from floating-point noise.
     */
    std::vector<CurveValidationResult> validate_interpolation(float tolerance = 1e-6f) const;

private:
    std::string name_;
    FilmSpectralSensitivity sensitivity_;
    FilmCharacteristicCurves characteristic_;
};
