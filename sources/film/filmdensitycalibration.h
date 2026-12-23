// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file filmdensitycalibration.h
 * @brief Converts Status-M measurement targets to negative spectral-dye coordinates.
 */

#include "filmdata.h"
#include "statusmdensitometer.h"

#include <array>

class FilmDyeModel;

/**
 * @class FilmDensityCalibration
 * @brief Converts published negative-film densitometry coordinates into the internal
 * FilmDyeModel spectral-basis coordinates.
 *
 * Why this exists:
 * Kodak's characteristic curves are Status-M measurements, while FilmDyeModel
 * synthesizes a wavelength-dependent optical-density spectrum. measurement-validation diagnostics
 * established that these coordinate systems are not numerically identical.
 * This class solves the nonlinear inverse problem so that a synthesized
 * negative, remeasured with Status M, reproduces the requested characteristic-
 * curve density excursion around the exact measured neutral spectral anchor.
 *
 * This is a calibration/coordinate conversion, not a creative contrast or
 * colour-look control. Targets outside the spectral model's achievable gamut
 * are mapped to the nearest finite least-squares state; the measured spectral
 * D-min is enforced as the lower physical boundary.
 * The explicitly diagnostic own-dye model instead uses its computational
 * zero-amount origin and absolute Status-M targets; no measured D-min is inferred.
 */
class FilmDensityCalibration {
public:
    /**
     * @brief Three double-precision components in the coordinate system of the calling operation.
     */
    using Vec3 = std::array<double, 3>;

    /**
     * @brief Iteration, conditioning and acceptance controls for the Status-M coordinate solve.
     */
    struct Settings {
        int iterations = 24;
        int line_search_steps = 8;
        double jacobian_step = 1e-3;
        double convergence_tolerance = 1e-6;
        double levenberg_marquardt_lambda = 1e-5;
        double maximum_update = 0.5;
        bool prepared_weights = false;
        // Double objective comparisons lose significance below about sqrt(epsilon).
        double gradient_tolerance = 1e-8;
    };

    /**
     * @brief Solved spectral coordinates, measured residuals and nonlinear convergence diagnostics.
     */
    struct Result {
        FilmDensity calibrated_density;
        Vec3 desired_status_m = { { 0.0, 0.0, 0.0 } };
        Vec3 measured_status_m = { { 0.0, 0.0, 0.0 } };
        Vec3 residual = { { 0.0, 0.0, 0.0 } };
        bool floor_projected = false;
        bool converged = false;
        bool valid = false;
        // Bounded solver diagnostics, evaluated before the final FP32 cast.
        Vec3 projected_gradient = {};
        bool stationary = false;
        int iterations = 0;
    };

    /**
     * @brief Binds the dye model and establishes its reference measurement and Jacobian.
     *
     * The dye model must outlive this calibration object. The overload without
     * explicit settings uses the default solver controls.
     */
    FilmDensityCalibration(const FilmDyeModel& model, const FilmDensity& zero_target,
                           const SampledCurve& minimum_spectral_density);

    /**
     * @brief Binds the dye model and establishes its reference measurement and Jacobian.
     *
     * The dye model must outlive this calibration object. The overload without
     * explicit settings uses the default solver controls.
     */
    FilmDensityCalibration(const FilmDyeModel& model, const FilmDensity& zero_target,
                           const SampledCurve& minimum_spectral_density, const Settings& settings);

    /**
     * @brief Reports whether the basis, reference and local inverse Jacobian initialized successfully.
     */
    bool valid() const;

    /**
     * @brief Solves a Status-M density target in the model's internal spectral-dye coordinates.
     */
    Result solve(const FilmDensity& target_status_m) const;

    /**
     * @brief Writes solved spectral-dye coordinates for a Status-M target and reports success.
     */
    bool calibrate(const FilmDensity& target_status_m, FilmDensity& calibrated_density) const;

    /**
     * @brief Returns the internal spectral-dye coordinates at the calibration reference point.
     */
    const Vec3& zero_target() const;

    /**
     * @brief Returns the spectral model's measured Status-M density at the reference point.
     */
    const Vec3& zero_measured() const;

    /**
     * @brief Returns the measured Status-M density of the minimum-density spectrum.
     */
    const Vec3& minimum_status_m() const;

    /**
     * @brief Returns the local Status-M derivative matrix at the reference coordinates.
     */
    const std::array<std::array<double, 3>, 3>& zero_jacobian() const;

    /**
     * @brief Returns the settings used to configure this processing stage.
     */
    const Settings& settings() const;

    /**
     * @brief Returns the minimum coordinates allowed by the calibrated dye model.
     */
    Vec3 minimum_coordinates() const;

private:
    /**
     * @brief Row-major 3 by 3 matrix used for measurement-coordinate Jacobians.
     */
    using Mat3 = std::array<std::array<double, 3>, 3>;

    Result solve_bounded(const FilmDensity& target) const;
    bool evaluate_bounded(const Vec3& input, Vec3& measured, Mat3& jacobian) const;

    static Vec3 to_vec3(const FilmDensity& density);

    static FilmDensity to_density(const Vec3& value);

    static bool finite(const Vec3& value);

    static Vec3 add(const Vec3& a, const Vec3& b);

    static Vec3 subtract(const Vec3& a, const Vec3& b);

    static double rms(const Vec3& value);

    static double max_abs(const Vec3& value);

    static bool solve_3x3(Mat3 matrix, Vec3 rhs, Vec3& solution);

    const FilmDyeModel& model_;
    StatusMDensitometer densitometer_;
    Settings settings_;
    Vec3 zero_target_ = { { 0.0, 0.0, 0.0 } };
    Vec3 zero_measured_ = { { 0.0, 0.0, 0.0 } };
    Vec3 minimum_status_m_ = { { 0.0, 0.0, 0.0 } };
    Mat3 zero_jacobian_ = { { { { 0.0, 0.0, 0.0 } }, { { 0.0, 0.0, 0.0 } }, { { 0.0, 0.0, 0.0 } } } };
    Vec3 lower_bound_ = {};
    std::vector<double> minimum_density_;
    std::vector<Vec3> basis_, products_;
    Vec3 product_sums_ = {};
    bool valid_ = false;
};
