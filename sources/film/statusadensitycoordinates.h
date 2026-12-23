// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file statusadensitycoordinates.h
 * @brief Solves Status-A coordinates against a stock-specific fixed spectral basis.
 */
#include "filmdata.h"
#include <array>
#include <vector>

/**
 * @class StatusADensityCoordinates
 * @brief Fixed native C/M/Y basis, zero additive spectrum. This is a measurement-
 * coordinate approximation, not measured dye growth or inferred film D-min.
 */
class StatusADensityCoordinates {
public:
    /**
     * @brief Three double-precision components in the coordinate system of the calling operation.
     */
    using Vec3 = std::array<double, 3>;

    /**
     * @brief Row-major 3 by 3 matrix used for measurement-coordinate Jacobians.
     */
    using Mat3 = std::array<Vec3, 3>;

    /**
     * @brief Solved C/M/Y amounts, measured Status-A densities and constrained-solver diagnostics.
     */
    struct Result {
        FilmDensity amounts;
        Vec3 measured = {}, residual = {}, projected_gradient = {};
        bool valid = false, converged = false, stationary = false;
        int iterations = 0;
    };

    /**
     * @brief Builds Status-A instrument products for the supplied fixed spectral-dye basis.
     */
    bool initialize(const FilmSpectralDyeDensity& source);

    /**
     * @brief Solves nonnegative C/M/Y amounts for the requested Status-A density target.
     */
    Result solve(const FilmDensity& target) const;

    /**
     * @brief Measures dye amounts and computes their Status-A Jacobian.
     */
    bool evaluate(const Vec3& amounts, Vec3& measured, Mat3& jacobian) const;

    /**
     * @brief Same prepared quadrature and initial Jacobian for direct CPU/GPU paths.
     */
    std::vector<float> packed() const;

    /**
     * @brief Returns the number of spectral integration samples.
     */
    std::size_t sample_count() const { return basis_.size(); }

    /**
     * @brief Returns the lowest supported basis wavelength in nanometres.
     */
    double minimum_wavelength() const { return minimum_; }

    /**
     * @brief Returns the highest supported basis wavelength in nanometres.
     */
    double maximum_wavelength() const { return maximum_; }

    /**
     * @brief Returns a Status-A channel weight at a wavelength in nanometres.
     */
    static double weight(int channel, double wavelength);

    /**
     * @brief Measure an arbitrary native PL spectrum on explicitly shared support.
     * This does not fit that spectrum to the C/M/Y basis.
     */
    static bool measure_spectrum(const SampledCurve& spectrum, double minimum, double maximum, Vec3& measured);

private:
    static bool solve_3x3(Mat3 matrix, Vec3 rhs, Vec3& result);
    static double max_abs(const Vec3& value);
    static double rms(const Vec3& value);
    std::vector<Vec3> basis_, weights_;
    Mat3 zero_jacobian_ = {};
    double minimum_ = 0, maximum_ = 0;
};
