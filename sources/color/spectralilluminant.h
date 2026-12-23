// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file spectralilluminant.h
 * @brief Provides the scene illuminant as a sampled spectral curve.
 */

#include "filmdata.h"

/**
 * @class SpectralIlluminant
 * @brief Provides the scene illuminant as a sampled spectral curve.
 */
class SpectralIlluminant {
public:
    /**
     * @brief Standard illuminants available for scene spectral reconstruction.
     */
    enum class Standard { D60 };

    /**
     * @brief Creates an empty instance to be populated before use.
     */
    SpectralIlluminant() = default;

    /**
     * @brief Constructs the SpectralIlluminant instance from the supplied configuration.
     */
    explicit SpectralIlluminant(Standard standard);

    /**
     * @brief Reports whether the selected illuminant has a valid sampled spectrum.
     */
    bool valid() const;

    /**
     * @brief Returns the sampled spectral power distribution of the selected illuminant.
     */
    const SampledCurve& curve() const;

    /**
     * @brief Apply this illuminant to a sampled spectral scene factor.
     *
     * The returned curve is sampled at the wavelengths of `spectral_factor`
     * and contains:
     *
     *     illuminated(lambda)
     *       = spectral_factor(lambda) * illuminant(lambda)
     *
     * For the rgb2spec path, spectral_factor is reflectance-like spectral
     * shape with the scene-linear magnitude restored by SpectralReconstructor.
     */
    SampledCurve illuminate(const SampledCurve& spectral_factor) const;

private:
    SampledCurve m_curve;
};
