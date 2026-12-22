// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file statusmdensitometer.h
 * @brief Measures spectral optical density in ISO Status-M coordinates.
 */

#include "filmdata.h"

#include <array>

/**
 * @class StatusMDensitometer
 * @brief ISO Status-M transmission densitometry used by Kodak colour-negative
 * sensitometric data. Filmviz uses this class only as a measurement system:
 * it converts a spectral optical-density curve back into the R/G/B density
 * coordinates used by the published characteristic curves.
 */
class StatusMDensitometer {
public:
    /**
     * @brief ISO Status-M red-, green- and blue-record optical densities.
     */
    using Density = std::array<double, 3>;

    /**
     * @brief Measure diffuse spectral density using the ISO Status-M spectral
     * products. Invalid input produces NaN components.
     */
    Density measure(const SampledCurve& spectral_density) const;

    /**
     * @brief Peak-normalized Status-M weighting function for diagnostics.
     * channel: 0=R, 1=G, 2=B.
     */
    static double weight(int channel, double wavelength_nm);

    /**
     * @brief Immutable, per-profile grid cache. Measurement arithmetic is unchanged.
     */
    void prepare_grid(const std::vector<float>& wavelengths);

private:
    static double log_product(int channel, double wavelength_nm);
    std::vector<float> grid_;
    std::vector<std::array<double, 3>> weights_;
};
