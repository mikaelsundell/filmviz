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
 * @brief Runtime package/variant selection. Every stock is interpreted by the same
 * rules for its image type and function; the selection names data, never calibration.
 */
struct CompactProfileSelection {
    /**
     * @brief Empty lets FilmPipeline resolve its catalog-selected native package.
     */
    std::string file;
    std::string variant;

    /**
     * @brief Camera-stage reversal processing, derived from the stock's function and image type.
     */
    bool monochrome_reversal = false;
    bool color_reversal = false;

    /**
     * @brief Diagnostic approximate total-density CMY basis, no measured mask.
     */
    bool own_dye_total_density = false;
    bool allow_draft = false;

    /**
     * @brief Spectral densities keep their measured wavelength support (production). False resamples
     * them onto the preparation grid, which then needs hold_spectral_density_endpoints where they end.
     */
    bool preserve_native_density_support = true;
    bool hold_spectral_density_endpoints = false;

    /**
     * @brief Representation fixes; false is retained only for attribution diagnostics.
     */
    bool align_density_basis_to_grid = true;
    bool uniform_sensitivity_prior = true;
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

        /**
         * @brief Log exposure of scene middle grey on the prepared characteristic axis. Profiles
         * publish every camera-film characteristic with middle grey at x = 0 (x.origin
         * `middle_grey`), so this is 0.
         */
        double middle_grey_log_exposure = std::numeric_limits<double>::quiet_NaN();

        /**
         * @brief Monochrome middle-grey exposure (the same value as middle_grey_log_exposure).
         */
        double monochrome_reference_log_exposure = std::numeric_limits<double>::quiet_NaN();

        /**
         * @brief Colour prints use the native Status-A fixed C/M/Y basis.
         */
        bool print_status_a_coordinates = false;

        /**
         * @brief Printer-timing grey aim: the Status-A density each print record reaches at x = 0
         * (x.alignment.reference_density, the Status A of the print's own midscale neutral).
         */
        std::array<float, 3> print_grey_status_a = {};
        FilmSpectralSensitivity sensitivity;
        FilmCharacteristicCurves characteristic;
        SampledCurve minimum_density, midscale_density;
        PrintFilmStock::SpectralDyeDensity print_dye;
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
