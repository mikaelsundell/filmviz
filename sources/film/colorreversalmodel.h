// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file colorreversalmodel.h
 * @brief Develops and synthesizes positive colour-reversal spectral density.
 */
#include "filmdata.h"
#include "preparedprofile.h"
#include "statusadensitycoordinates.h"

/**
 * @class ColorReversalModel
 * @brief A positive, native fixed-basis reversal approximation. No negative density
 * model, print film, inferred base or borrowed dye amplitudes are involved.
 */
class ColorReversalModel {
public:
    /**
     * @brief Builds the reversal spectral basis on the requested supported wavelength grid.
     */
    bool initialize(const FilmSpectralDyeDensity& source, float minimum, float maximum, float step);

    /**
     * @brief Prepares the stock characteristic curves for positive development.
     */
    bool prepare_development(const FilmCharacteristicCurves& curves, bool prepared);

    /**
     * @brief Maps log exposure to the prepared reversal dye coordinates.
     */
    FilmDensity develop(const FilmLogExposure& exposure) const;

    /**
     * @brief Measures synthesized dye amounts in Status-A density coordinates.
     */
    FilmDensity measure(const FilmDensity& amounts) const;

    /**
     * @brief Synthesizes reversal spectral density from dye amounts.
     */
    SampledCurve synthesize(const FilmDensity& amounts) const;

    /**
     * @brief Returns the stock-specific common-exposure dye-coordinate trajectories.
     */
    const std::array<SampledCurve, 3>& growth() const { return growth_; }

    /**
     * @brief Solves the requested Status-A target and synthesizes its spectral density.
     */
    SampledCurve density(const FilmDensity& status_a, StatusADensityCoordinates::Result& result) const;

    /**
     * @brief Returns the fixed spectral-dye basis used for reversal synthesis.
     */
    const FilmSpectralDyeDensity& basis() const { return basis_; }

    /**
     * @brief Returns the Status-A measurement-coordinate solver for this basis.
     */
    const StatusADensityCoordinates& coordinates() const { return coordinates_; }

    /**
     * @brief Returns the lower supported synthesis wavelength in nanometres.
     */
    float minimum() const { return minimum_; }

    /**
     * @brief Returns the upper supported synthesis wavelength in nanometres.
     */
    float maximum() const { return maximum_; }

private:
    FilmSpectralDyeDensity basis_;
    std::array<SampledCurve, 3> growth_;
    std::array<PreparedCurveLookup, 3> growth_tables_;
    bool prepared_ = true;
    std::vector<std::array<float, 3>> spectral_basis_;
    StatusADensityCoordinates coordinates_;
    float minimum_ = 0, maximum_ = 0, step_ = 5;
};
