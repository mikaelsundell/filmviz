// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file compactprofileadapter.h
 * @brief Prepares packaged measurements for the selected film-rendering model.
 */

#include "filmstock.h"
#include "printfilmstock.h"

#include <array>
#include <limits>
#include <string>
#include <vector>

/**
 * @brief Runtime package/variant selection and explicit renderer-specific interpretation policies.
 */
struct CompactProfileSelection {
    /**
     * @brief Empty lets FilmPipeline resolve its catalog-selected native package.
     */
    std::string file;
    std::string variant;
    std::string sensitivity_variant;
    std::string sensitivity_role;
    std::string effects_variant;
    std::string granularity_variant;

    /**
     * @brief Explicit source representation when a PDF publishes both logH and stops.
     */
    std::string characteristic_group;

    /**
     * @brief Relative stop coordinates need no invented absolute lux-second offset.
     */
    bool relative_camera_stops = false;
    bool source_midscale_reference = false;

    /**
     * @brief Qualified own-source exposure interval scale; absolute origin stays unclaimed.
     */
    double source_log_exposure_per_coordinate = std::numeric_limits<double>::quiet_NaN();
    double source_exposure_coordinate_origin = 0;
    bool monochrome_reversal = false;
    bool color_reversal = false;
    bool reversal_source_neutral_reference = false;

    /**
     * @brief Explicit coordinate-basis interpretation; no normalization is asserted.
     */
    bool source_defined_reversal_dyes = false;

    /**
     * @brief Explicit approximate total-density CMY basis, no measured mask.
     */
    bool own_dye_total_density = false;

    /**
     * @brief Shipping approximate looks require print; unprinted coordinate RGB is diagnostic.
     */
    bool requires_print = false;

    /**
     * @brief Optional same-stock reference development preserves a common exposure axis.
     */
    std::string monochrome_reference_variant;
    double monochrome_reference_density = std::numeric_limits<double>::quiet_NaN();
    bool print_status_a_coordinates = false;
    std::array<double, 3> print_density_amplitudes = { { std::numeric_limits<double>::quiet_NaN(),
                                                         std::numeric_limits<double>::quiet_NaN(),
                                                         std::numeric_limits<double>::quiet_NaN() } };
    bool allow_draft = false;
    bool allow_relative_sensitivity = false;
    bool hold_spectral_density_endpoints = false;
    bool preserve_native_density_support = false;

    /**
     * @brief Representation fixes; false is retained only for attribution diagnostics.
     */
    bool align_density_basis_to_grid = true;
    bool uniform_sensitivity_prior = true;

    /**
     * @brief Used only when the source has camera stops but no observed logE mapping.
     * These are explicit renderer conventions, never measurements inferred from EI.
     */
    double stop_zero_log_exposure = std::numeric_limits<double>::quiet_NaN();
    double log_exposure_per_stop = std::numeric_limits<double>::quiet_NaN();
};

/**
 * @class CompactProfileAdapter
 * @brief Semantic preparation for existing model classes. No PDF extraction, source
 * mutation, density-system conversion or fitted visual compensation belongs here.
 */
class CompactProfileAdapter {
public:
    /**
     * @brief Selects camera-film or print-film preparation.
     */
    enum class Stage { Negative, Print };

    /**
     * @brief Typed curves, resolved references and qualifications prepared from a runtime package.
     */
    struct Data {
        std::string id, name, source_status, source_digest, variant;
        bool monochrome = false;
        bool reversal = false;
        FilmSpectralDyeDensity reversal_dye;
        FilmSpectralDyeDensity own_negative_dye;
        double reversal_reference_log_exposure = std::numeric_limits<double>::quiet_NaN();
        double monochrome_reference_log_exposure = std::numeric_limits<double>::quiet_NaN();
        bool print_status_a_coordinates = false;
        std::array<float, 3> print_lad = {};
        FilmSpectralSensitivity sensitivity;
        FilmCharacteristicCurves characteristic;
        SampledCurve minimum_density, midscale_density;
        PrintFilmStock::SpectralDyeDensity print_dye;
        std::array<double, 3> print_density_amplitudes = { { 0, 0, 0 } };
        std::array<SampledCurve, 3> mtf;
        FilmGrainCurves grain;
        std::vector<std::string> notes;
    };

    /**
     * @brief Reports whether compact-profile adaptation is available in this build.
     */
    static bool available();

    /**
     * @brief Validates the selection and prepares stage-specific data on the requested wavelength grid.
     *
     * @return False with an explanatory error when package data or its interpretation is unsupported.
     */
    static bool prepare(const CompactProfileSelection& selection, Stage stage, float wavelength_min,
                        float wavelength_max, float wavelength_step, Data& result, std::string& error);
};
