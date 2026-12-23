// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file preparedprofile.h
 * @brief Indexes native curves and prepares immutable exposure-integration tables.
 */
#include "filmdata.h"
#include <cstdint>
#include <functional>

/**
 * @class PreparedCurveLookup
 * @brief A regular index over an immutable native piecewise-linear curve. Bins point
 * to original segments: no flattening of kinks and no new approximation error.
 */
class PreparedCurveLookup {
public:
    /**
     * @brief Builds a regular segment index while retaining the original curve knots.
     */
    bool build(const SampledCurve& source, std::size_t bins = 4096);

    /**
     * @brief Reports whether a nonempty native-curve index or wavelength table has been built.
     */
    bool valid() const { return !bins_.empty(); }

    /**
     * @brief Samples the native piecewise-linear curve, clamping outside its endpoints.
     */
    float sample_clamped(float position) const;

    /**
     * @brief Returns the storage accounted for by the prepared table.
     */
    std::size_t bytes() const;

private:
    SampledCurve native_;
    std::vector<std::uint32_t> bins_;
    double scale_ = 0;
};

/**
 * @class PreparedExposureTable
 * @brief Uniform wavelength samples of constant profile data, prepared once. Runtime
 * spectra retain their original integration order and mathematical operations.
 */
class PreparedExposureTable {
public:
    /**
     * @brief Prepared illuminant and linear R/G/B sensitivity values at one wavelength.
     */
    using Row = std::array<float, 4>;  // illuminant, linear R/G/B sensitivity
    /**
     * @brief Samples constant wavelength data once for subsequent exposure integration.
     */
    bool build(float minimum, float maximum, float step, const std::function<Row(float)>& evaluate, bool print_stage);

    /**
     * @brief Reports whether a nonempty native-curve index or wavelength table has been built.
     */
    bool valid() const { return !positions_.empty(); }

    /**
     * @brief Integrates the input spectrum against the prepared wavelength rows.
     */
    FilmExposure expose(const SampledCurve& spectrum) const;

    /**
     * @brief Returns the storage accounted for by the prepared table.
     */
    std::size_t bytes() const;

private:
    std::vector<float> positions_;
    std::vector<Row> rows_;
    float step_ = 0;
    bool print_stage_ = false;
};
