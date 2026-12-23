// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file spectralreconstructor.h
 * @brief Reconstructs spectral reflectance from RGB using rgb2spec tables.
 */

#include "filmdata.h"
#include "mitsuba/rgb2spec.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

/**
 * @class SpectralReconstructor
 * @brief Reconstructs spectral reflectance from RGB using rgb2spec tables.
 */
class SpectralReconstructor {
public:
    /**
     * @brief Selects table lookup or lookup followed by forward-model refinement.
     */
    enum class Method { Lookup, Optimized };

    /**
     * @brief Reconstructed polynomial coefficients and the associated intensity scale.
     */
    struct Spectrum {
        float coeff[RGB2SPEC_N_COEFFS] = { 0.0f, 0.0f, 0.0f };

        float scale = 1.0f;
    };

    /**
     * @brief Creates an empty instance to be populated before use.
     */
    SpectralReconstructor() = default;

    /**
     * @brief Constructs the SpectralReconstructor instance from the supplied configuration.
     */
    explicit SpectralReconstructor(const std::string& filename);

    /**
     * @brief Releases resources owned by the SpectralReconstructor instance.
     */
    ~SpectralReconstructor();

    /**
     * @brief Disables copying because this object owns noncopyable processing state.
     */
    SpectralReconstructor(const SpectralReconstructor&) = delete;

    /**
     * @brief Disables assignment because this object owns noncopyable processing state.
     */
    SpectralReconstructor& operator=(const SpectralReconstructor&) = delete;

    /**
     * @brief Transfers ownership of the source object's resources into this instance.
     */
    SpectralReconstructor(SpectralReconstructor&& other) noexcept;

    /**
     * @brief Releases current resources and takes ownership of the source object's state.
     */
    SpectralReconstructor& operator=(SpectralReconstructor&& other) noexcept;

    /**
     * @brief Loads a reconstruction table and its optional forward model.
     */
    bool load(const std::string& filename);

    /**
     * @brief Releases the loaded reconstruction table.
     */
    void reset();

    /**
     * @brief Reports whether a reconstruction table is loaded.
     */
    bool valid() const;

    /**
     * @brief Returns the loaded rgb2spec table filename.
     */
    const std::string& filename() const;

    /**
     * @brief Reconstruct rgb2spec coefficients. Lookup preserves the normal fast path.
     * Optimized performs rgb2spec_fetch_opt(), which applies one LM refinement
     * against the forward model stored in the .spec file.
     */
    Spectrum reconstruct(const std::array<float, 3>& linear_rgb, Method method = Method::Lookup) const;

    /**
     * @brief Evaluates an existing reconstruction at the given wavelength in nanometres.
     */
    float evaluate(const Spectrum& spectrum, float wavelength_nm) const;

    /**
     * @brief Sample an already reconstructed polynomial. This avoids performing a new
     * rgb2spec lookup when the same spectrum is needed at multiple resolutions.
     */
    SampledCurve sample(const Spectrum& spectrum, float wavelength_min_nm = 360.0f, float wavelength_max_nm = 830.0f,
                        float wavelength_step_nm = 5.0f) const;

    /**
     * @brief Reconstructs input RGB and samples the result on a wavelength grid.
     */
    SampledCurve reconstruct_sampled(const std::array<float, 3>& linear_rgb, float wavelength_min_nm = 360.0f,
                                     float wavelength_max_nm = 830.0f, float wavelength_step_nm = 5.0f,
                                     Method method = Method::Lookup) const;

    /**
     * @brief Re-evaluate a reconstructed spectrum using the exact forward RGB weights
     * embedded in the .spec file. For an ACES2065_1 model this is the same
     * D60/CIE forward model used by rgb2spec_opt when the table was generated.
     */
    std::array<float, 3> forward_rgb(const Spectrum& spectrum) const;

    /**
     * @brief Reports whether the loaded table includes forward RGB integration data.
     */
    bool has_forward_model() const;

    /**
     * @brief Copies reconstruction and forward-model tables for direct renderer preparation.
     */
    bool copy_model_data(std::uint32_t& resolution, std::vector<float>& scale, std::vector<float>& data,
                         std::uint32_t& forward_count, std::vector<float>& forward) const;

private:
    RGB2Spec* model_ = nullptr;
    std::string filename_;
};
