// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file filmdyemodel.h
 * @brief Synthesizes negative spectral density from calibrated dye coordinates.
 */

#include "filmdata.h"
#include "filmstock.h"

#include <cstddef>
#include <string>

/**
 * @class FilmDyeModel
 * @brief Negative spectral-density basis model reconstructed from a stock's published density data.
 *
 * The model owns the measured minimum and midscale-neutral spectra and an
 * inferred C/M/Y-forming spectral basis. It deliberately does not know about
 * ISO Status-M densitometry. That distinction is important: the numerical
 * R/G/B densities published on Kodak sensitometric curves are measurement
 * coordinates, not automatically the same coordinates as this spectral basis.
 *
 * Production code must therefore pass negative characteristic-curve densities
 * through FilmDensityCalibration before calling synthesize_density(). The
 * calibration solves the Status-M -> spectral-basis coordinate relationship.
 *
 * Diagnostics, examples and tests may call this class directly to inspect the
 * uncalibrated dye synthesis.
 */
class FilmDyeModel {
public:
    /**
     * @brief Reference reconstruction, basis scaling and calibration error measurements.
     */
    struct Diagnostics {
        // Stage 1 partition diagnostics.
        float rms_reconstruction_error = 0.0f;
        float max_abs_reconstruction_error = 0.0f;
        float max_error_wavelength_nm = 0.0f;

        float cyan_peak_wavelength_nm = 0.0f;
        float magenta_peak_wavelength_nm = 0.0f;
        float yellow_peak_wavelength_nm = 0.0f;

        float cyan_prior_center_nm = 0.0f;
        float magenta_prior_center_nm = 0.0f;
        float yellow_prior_center_nm = 0.0f;

        float cyan_prior_sigma_nm = 0.0f;
        float magenta_prior_sigma_nm = 0.0f;
        float yellow_prior_sigma_nm = 0.0f;

        float cyan_integrated_fraction = 0.0f;
        float magenta_integrated_fraction = 0.0f;
        float yellow_integrated_fraction = 0.0f;

        std::size_t sample_count = 0;

        // Stage 2 calibration diagnostics. calibration_log_exposure is the middle-grey placement;
        // calibration_record_density is the ISO Status M of the measured midscale neutral, the
        // record densities at which the basis reconstructs that spectrum.
        float calibration_log_exposure = 0.0f;

        FilmDensity minimum_record_density;
        FilmDensity calibration_record_density;
        FilmDensity calibration_record_increment;

        float calibration_rms_error = 0.0f;
        float calibration_max_abs_error = 0.0f;
        float calibration_max_error_wavelength_nm = 0.0f;
    };

    /**
     * @brief Loads and calibrates the selected negative dye model from runtime measurements.
     */
    bool load_profile(const std::string& resources, const std::string& identifier, const FilmStock& stock,
                      float wavelength_min_nm = 380.0f, float wavelength_max_nm = 700.0f,
                      float wavelength_step_nm = 5.0f, float calibration_log_exposure = -0.515f);

    /**
     * @brief Reports whether the spectral dye model has a usable initialized basis.
     */
    bool valid() const;

    /**
     * @brief Builds the negative spectral basis from minimum and midscale spectra and stock curves.
     */
    bool estimate_from_curves(const SampledCurve& minimum, const SampledCurve& midscale, const FilmStock& stock,
                              float wavelength_min_nm, float wavelength_max_nm, float wavelength_step_nm,
                              float calibration_log_exposure, bool align_basis_grid = true,
                              bool uniform_sensitivity_prior = true);

    /**
     * @brief Reports whether characteristic-reference calibration has been established.
     */
    bool calibrated() const;

    /**
     * @brief Effective signed own-dye basis, not a measured mask or concentrations.
     * Legacy reference getters hold a computational origin/unit state in this
     * approximation mode; never export those as measured D-min or neutral data.
     */
    bool initialize_total_density_basis(const FilmSpectralDyeDensity& dyes, float minimum, float maximum, float step);

    /**
     * @brief Reports whether the model uses total-density C/M/Y curves instead of a separate base spectrum.
     */
    bool total_density_basis() const { return total_density_basis_; }

    /**
     * @brief Enables or disables prepared native-curve lookup tables.
     */
    void prepare_runtime_tables(bool enabled);

    /**
     * @brief Returns the minimum-density spectrum used by the negative model.
     */
    const SampledCurve& minimum_density() const;

    /**
     * @brief Returns the stock's midscale neutral reference spectrum.
     */
    const SampledCurve& midscale_neutral_density() const;

    /**
     * @brief Returns the midscale-neutral density increment above the minimum spectrum.
     */
    const SampledCurve& neutral_increment() const;

    /**
     * @brief Neutral-state contributions. These sum to the measured neutral increment.
     */
    const SampledCurve& cyan_contribution() const;

    /**
     * @brief Returns the inferred magenta-forming contribution to the neutral density increment.
     */
    const SampledCurve& magenta_contribution() const;

    /**
     * @brief Returns the inferred yellow-forming contribution to the neutral density increment.
     */
    const SampledCurve& yellow_contribution() const;

    /**
     * @brief Per-unit developed record-density basis functions.
     */
    const SampledCurve& cyan_basis_per_record_density() const;

    /**
     * @brief Returns the magenta spectral basis per unit internal record coordinate.
     */
    const SampledCurve& magenta_basis_per_record_density() const;

    /**
     * @brief Returns the yellow spectral basis per unit internal record coordinate.
     */
    const SampledCurve& yellow_basis_per_record_density() const;

    /**
     * @brief Returns the neutral increment reconstructed from the inferred dye contributions.
     */
    const SampledCurve& reconstructed_increment() const;

    /**
     * @brief Returns the midscale spectrum reconstructed before characteristic calibration.
     */
    const SampledCurve& reconstructed_midscale() const;

    /**
     * @brief Returns the spectral residual of the initial reference reconstruction.
     */
    const SampledCurve& residual() const;

    /**
     * @brief Returns the midscale spectrum after characteristic-reference calibration.
     */
    const SampledCurve& calibrated_reconstructed_midscale() const;

    /**
     * @brief Returns the spectral residual after characteristic-reference calibration.
     */
    const SampledCurve& calibration_residual() const;

    /**
     * @brief Returns the model's reference reconstruction and calibration diagnostics.
     */
    const Diagnostics& diagnostics() const;

    /**
     * @brief Synthesize total diffuse spectral density from FilmDyeModel coordinates.
     * In the production pipeline these coordinates come from
     * FilmDensityCalibration, not directly from Kodak Status-M sensitometry.
     */
    SampledCurve synthesize_density(const FilmDensity& spectral_coordinate) const;

    /**
     * @brief Spectral transmittance T(lambda) = 10^(-D(lambda)).
     */
    SampledCurve synthesize_transmittance(const FilmDensity& spectral_coordinate) const;

    /**
     * @brief Convenience helpers for a neutral sensitometric exposure where all
     * three film records receive the same log exposure.
     */
    FilmDensity neutral_record_density(const FilmStock& stock, float log_exposure) const;

    /**
     * @brief Synthesizes neutral negative density at the supplied stock log exposure.
     */
    SampledCurve synthesize_neutral_density(const FilmStock& stock, float log_exposure) const;

    /**
     * @brief Synthesizes neutral negative transmittance at the supplied stock log exposure.
     */
    SampledCurve synthesize_neutral_transmittance(const FilmStock& stock, float log_exposure) const;

private:
    bool estimate_from_stock(const FilmStock& stock, float wavelength_min_nm, float wavelength_max_nm,
                             float wavelength_step_nm, bool align_basis_grid = false,
                             bool uniform_sensitivity_prior = false);

    bool calibrate_to_characteristic(const FilmStock& stock, float calibration_log_exposure);

    static float sample_characteristic_clamped(const SampledCurve& curve, float log_exposure);

    SampledCurve minimum_density_;
    SampledCurve midscale_neutral_density_;
    SampledCurve neutral_increment_;

    SampledCurve cyan_contribution_;
    SampledCurve magenta_contribution_;
    SampledCurve yellow_contribution_;

    SampledCurve cyan_basis_per_record_density_;
    SampledCurve magenta_basis_per_record_density_;
    SampledCurve yellow_basis_per_record_density_;

    SampledCurve reconstructed_increment_;
    SampledCurve reconstructed_midscale_;
    SampledCurve residual_;

    SampledCurve calibrated_reconstructed_midscale_;
    SampledCurve calibration_residual_;

    Diagnostics diagnostics_;
    bool calibrated_ = false;
    bool total_density_basis_ = false;
    std::vector<float> minimum_on_basis_;
};
