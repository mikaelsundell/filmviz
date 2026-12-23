// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file filmprocessor.h
 * @brief Integrates negative exposure and evaluates characteristic curves.
 */

#include "filmdata.h"
#include "filmstock.h"
#include "mitsuba/rgb2spec.h"
#include "preparedprofile.h"

#include <array>

/**
 * @class FilmProcessor
 * @brief Integrates negative exposure and evaluates characteristic curves.
 */
class FilmProcessor {
public:
    /**
     * @brief Negative exposure, neutral-balance and wavelength-integration settings.
     */
    struct Settings {
        float exposure_stops = 0.0f;
        float log_exposure_calibration = 0.0f;

        float wavelength_min_nm = 380.0f;
        float wavelength_max_nm = 700.0f;
        float wavelength_step_nm = 5.0f;

        bool neutral_balance = true;
        bool prepared_tables = false;
    };

    /**
     * @brief Binds reconstruction, stock and illuminant data for negative development.
     */
    FilmProcessor(RGB2Spec* rgb2spec_model, const FilmStock& stock, const SampledCurve& illuminant,
                  const Settings& settings);

    /**
     * @brief Integrate an already-illuminated scene spectrum against the stock's
     * measured R/G/B spectral sensitivities.
     *
     * This is the core negative-exposure operation:
     *
     *     H_channel = sum E(lambda) * S_channel(lambda) * delta_lambda
     *
     * No log conversion, neutral balance, exposure-stop adjustment or
     * characteristic-curve development is applied here.
     */
    FilmExposure expose(const SampledCurve& illuminated_spectrum) const;

    /**
     * @brief Reconstructs AP0 input and integrates its negative exposure.
     */
    FilmExposure expose(const std::array<float, 3>& aces_rgb) const;

    /**
     * @brief Converts exposure to the configured balanced log-exposure coordinates.
     */
    FilmLogExposure log_exposure(const FilmExposure& exposure) const;

    /**
     * @brief Evaluate the stock characteristic curves. For the Verita production
     * profile these R/G/B values are Kodak sensitometric/Status-M density
     * coordinates; they are not passed directly to FilmDyeModel in production.
     */
    FilmDensity develop(const FilmLogExposure& exposure) const;

    /**
     * @brief Runs negative exposure and development, returning measured density coordinates.
     */
    FilmDensity process(const std::array<float, 3>& aces_rgb) const;

    /**
     * @brief Returns the per-record exposure gains derived for the configured reference.
     */
    const FilmExposureBalance& balance() const;

    /**
     * @brief Returns the settings used to configure this processing stage.
     */
    const Settings& settings() const;

    /**
     * @brief Return the illuminant exactly as sampled by the processor:
     * wavelength_min_nm .. wavelength_max_nm at wavelength_step_nm.
     */
    SampledCurve sampled_illuminant() const;

private:
    FilmExposureBalance derive_neutral_balance() const;

    static float log_sensitivity_to_linear(const SampledCurve& curve, float wavelength_nm);

    static float sample_characteristic_clamped(const SampledCurve& curve, float log_exposure);

    RGB2Spec* rgb2spec_model_;
    const FilmStock& stock_;
    const SampledCurve& illuminant_;
    Settings settings_;
    FilmExposureBalance balance_;
    PreparedExposureTable exposure_table_;
    std::array<PreparedCurveLookup, 3> characteristic_tables_;
};
