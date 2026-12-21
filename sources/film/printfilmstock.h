// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file printfilmstock.h
 * @brief Stores packaged print sensitivities, characteristics, dyes and effect curves.
 */

#include "filmdata.h"
#include "filmstock.h"

#include <string>
#include <vector>

/**
 * @class PrintFilmStock
 * @brief Typed source-data container for imported print-film measurements. No simulation
 * belongs here. Rendering-only initialization keeps unassigned auxiliary
 * sensitivities separate rather than fabricating a complete measurement set.
 */
class PrintFilmStock {
public:
    /**
     * @brief Print-record spectral sensitivities, with auxiliary unassigned curves retained separately.
     */
    struct SpectralSensitivity {
        SampledCurve yellow_forming_log;
        SampledCurve magenta_forming_log;
        SampledCurve cyan_forming_log;

        // The Kodak sensitivity graph contains two short disconnected traces
        // near 370-400 nm. Their layer identity is intentionally left
        // unresolved until we have a defensible interpretation.
        SampledCurve auxiliary_trace_a_log;
        SampledCurve auxiliary_trace_b_log;
    };

    /**
     * @brief Print red-, green- and blue-record density curves over exposure.
     */
    struct CharacteristicCurves {
        SampledCurve red_density;
        SampledCurve green_density;
        SampledCurve blue_density;
    };

    /**
     * @brief Shared positive-film spectral dye and visual-neutral measurement container.
     */
    using SpectralDyeDensity = FilmSpectralDyeDensity;

    /**
     * @brief Per-channel print MTF percentages over spatial frequency in cycles/mm.
     */
    struct ModulationTransferFunction {
        SampledCurve red_response_percent;
        SampledCurve green_response_percent;
        SampledCurve blue_response_percent;
    };

    /**
     * @brief Per-record density and diffuse-RMS print-grain measurement curves.
     */
    struct DiffuseRMSGranularity {
        // Density traces drawn on the left-hand axis of the Kodak graph.
        SampledCurve red_density;
        SampledCurve green_density;
        SampledCurve blue_density;

        // RMS granularity traces drawn on the logarithmic right-hand axis.
        SampledCurve red_rms;
        SampledCurve green_rms;
        SampledCurve blue_rms;
    };

    /**
     * @brief Creates an empty instance to be populated before use.
     */
    PrintFilmStock() = default;

    /**
     * @brief Constructs the PrintFilmStock instance from the supplied configuration.
     */
    explicit PrintFilmStock(const std::string& name);

    /**
     * @brief Loads the selected print stock from the installed runtime inventory.
     */
    bool load_profile(const std::string& resources, const std::string& identifier);

    /**
     * @brief Reports whether the required print measurement curves have been initialized.
     */
    bool valid() const;

    /**
     * @brief Rendering inputs only: no fabricated auxiliary sensitivity, grain or MTF.
     */
    bool initialize_render_data(const SpectralSensitivity& sensitivity, const CharacteristicCurves& characteristic,
                                const SpectralDyeDensity& dye_density, bool native_status_a_coordinates = false);

    /**
     * @brief Reports whether print development uses the stock's native Status-A coordinate model.
     */
    bool uses_native_status_a_coordinates() const { return native_status_a_coordinates_; }

    /**
     * @brief Returns the print-stock display name.
     */
    const std::string& name() const;

    /**
     * @brief Returns the typed print spectral sensitivity curves.
     */
    const SpectralSensitivity& sensitivity() const;

    /**
     * @brief Returns the print density-versus-exposure curves.
     */
    const CharacteristicCurves& characteristic() const;

    /**
     * @brief Returns the stock's spectral dye and neutral reference curves.
     */
    const SpectralDyeDensity& dye_density() const;

    /**
     * @brief Returns the print modulation-transfer measurement curves.
     */
    const ModulationTransferFunction& mtf() const;

    /**
     * @brief Returns the print diffuse-RMS granularity measurements.
     */
    const DiffuseRMSGranularity& granularity() const;

    /**
     * @brief Validate SampledCurve interpolation at every native knot.
     */
    std::vector<CurveValidationResult> validate_interpolation(float tolerance = 1e-6f) const;

private:
    std::string name_;

    SpectralSensitivity sensitivity_;
    CharacteristicCurves characteristic_;
    SpectralDyeDensity dye_density_;
    ModulationTransferFunction mtf_;
    DiffuseRMSGranularity granularity_;
    bool render_data_only_ = false;
    bool native_status_a_coordinates_ = false;
};
