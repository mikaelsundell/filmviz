// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file printfilmprocessor.h
 * @brief Integrates printer exposure and evaluates print characteristic curves.
 */

#include "filmdata.h"
#include "preparedprofile.h"
#include "printfilmstock.h"

/**
 * @class PrintFilmProcessor
 * @brief Integrates printer exposure and evaluates print characteristic curves.
 */
class PrintFilmProcessor {
public:
    /**
     * @brief Printer exposure, neutral-reference and wavelength-integration controls.
     */
    struct Settings {
        float exposure_stops = 0.0f;
        float log_exposure_calibration = 0.0f;

        float wavelength_min_nm = 380.0f;
        float wavelength_max_nm = 700.0f;
        float wavelength_step_nm = 5.0f;

        // Kodak's spectral dye-density graph is normalized around a
        // visual-neutral density of 1.0.
        float reference_status_a_density = 1.0f;
        std::array<float, 3> reference_status_a_densities = { { 0, 0, 0 } };

        // Traditional printer-light scale. The neutral calibration point is
        // 25/25/25 and one printer-light point equals 0.025 LogE.
        float printer_light_red = 25.0f;
        float printer_light_green = 25.0f;
        float printer_light_blue = 25.0f;
        float printer_light_log_exposure_per_point = 0.025f;
        bool prepared_tables = false;
    };

    /**
     * @brief Reference print exposures and the per-record offsets used for printer balancing.
     */
    struct Balance {
        FilmExposure neutral_reference_exposure;

        FilmLogExposure neutral_reference_raw_log_exposure;
        FilmLogExposure target_log_exposure;

        float red_log_offset = 0.0f;
        float green_log_offset = 0.0f;
        float blue_log_offset = 0.0f;
    };

    /**
     * @brief Binds print-stock curves, printer illumination and exposure settings.
     */
    PrintFilmProcessor(const PrintFilmStock& stock, const SampledCurve& printer_illuminant,
                       const SampledCurve& reference_negative_transmittance, const Settings& settings);

    /**
     * @brief Reports whether the print stock, illumination and balancing state are usable.
     */
    bool valid() const;

    /**
     * @brief Integrates transmitted printer light against print-stock sensitivities.
     */
    FilmExposure expose(const SampledCurve& negative_transmittance) const;

    /**
     * @brief Converts integrated print exposure to balanced characteristic-curve coordinates.
     */
    FilmLogExposure log_exposure(const FilmExposure& exposure) const;

    /**
     * @brief Evaluates the print characteristic curves in their measured density coordinates.
     */
    FilmDensity develop(const FilmLogExposure& exposure) const;

    /**
     * @brief Runs print exposure and development for negative transmittance.
     */
    FilmDensity process(const SampledCurve& negative_transmittance) const;

    /**
     * @brief Returns the configured printer reference and record exposure offsets.
     */
    const Balance& balance() const;

    /**
     * @brief Returns the settings used to configure this processing stage.
     */
    const Settings& settings() const;

    /**
     * @brief Returns the printer spectral power distribution supplied to the processor.
     */
    const SampledCurve& printer_illuminant() const;

    /**
     * @brief Replace the three printer-record calibration offsets after an external
     * full-chain calibration solve. This changes only the printer operating
     * point; spectral exposure integration and print development are unchanged.
     */
    void set_balance_log_offsets(float red_log_offset, float green_log_offset, float blue_log_offset);

    /**
     * @brief Relative Planckian SPD, peak-normalized to 1.0. This is an explicit
     * approximation for the initial printer-light prototype and can later be
     * replaced by a measured printer/filter SPD without changing the processor.
     */
    static SampledCurve make_blackbody_illuminant(float kelvin, float wavelength_min_nm = 380.0f,
                                                  float wavelength_max_nm = 700.0f, float wavelength_step_nm = 5.0f);

private:
    bool derive_balance(const SampledCurve& reference_negative_transmittance);

    static float log_sensitivity_to_linear(const SampledCurve& curve, float wavelength_nm);

    static float sample_characteristic_clamped(const SampledCurve& curve, float log_exposure);

    static float inverse_characteristic(const SampledCurve& curve, float target_density);

    const PrintFilmStock& stock_;
    SampledCurve printer_illuminant_;
    Settings settings_;
    Balance balance_;
    bool valid_ = false;
    PreparedExposureTable exposure_table_;
    std::array<PreparedCurveLookup, 3> characteristic_tables_;
};
