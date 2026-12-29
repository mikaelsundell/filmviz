// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file imageprocessor.h
 * @brief Processes image files through film transforms and spatial effects.
 */

#include "filmformat.h"
#include "granularitymodel.h"
#include "inputtransform.h"
#include "outputtransform.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>

class FilmPipeline;

/**
 * @class ImageProcessor
 * @brief Processes image files through film transforms and spatial effects.
 */
class ImageProcessor {
public:
    /**
     * @brief Output encoding selected from the shared OCIO output-transform catalogue.
     */
    using Output = OutputTransform::Encoding;

    /**
     * @brief Progress callback receiving the processing-stage label, completed count and total count.
     */
    using Progress = std::function<void(const char* stage, int completed, int total)>;

    /**
     * @brief Cancellation callback; returning true requests that processing stop.
     */
    using Cancel = std::function<bool()>;

    /**
     * @brief Image output, LUT acceleration, grain, halation and MTF controls.
     */
    struct Settings {
        int lut_size = 33;
        bool use_lut_acceleration = true;
        Output output = Output::Rec709Gamma24;

        float negative_grain_strength = 0.0f;
        float print_grain_strength = 0.0f;
        float grain_size_pixels = 1.0f;  // Size multiplier: 1px at 2048px-wide Super 35.
        float grain_chroma = 1.0f;
        bool grain_tonal_enabled = true;
        float grain_shadows = 1.0f;
        float grain_midtones = 1.0f;
        float grain_highlights = 1.0f;

        std::uint32_t grain_seed = 1u;

        std::string film_format = FilmFormatCatalog::default_format().identifier;
        float image_width_mm = FilmFormatCatalog::default_format().image_width_mm;
        float negative_mtf_amount = 0.0f;
        float print_mtf_amount = 0.0f;

        // Spatial negative-stage halation. It is deliberately excluded from
        // LUT generation because it depends on neighbouring pixels and is
        // applied to negative exposure before development.
        float halation_strength = 0.0f;
        float halation_radius_pixels = 12.0f;
        float halation_threshold = 0.7f;
    };

    /**
     * @brief Keeps Rec.709-weighted grain luminance fixed while scaling only the
     * differences between channel noise. Zero is neutral grain; one preserves
     * the correlated per-channel result.
     */
    static std::array<float, 3> mix_grain_chroma(const std::array<float, 3>& density_noise, float chroma);

    /**
     * @brief Builds negative and print output residuals from local grain-response Jacobians.
     */
    static std::array<float, 6> grain_residuals(const std::array<float, 24>& response,
                                                const std::array<float, 3>& linear,
                                                const GranularityModel::Texture& texture, std::uint32_t seed, int x,
                                                int y, float negative_strength, float print_strength);

    /**
     * @brief Combines linear RGB and grain residuals, keeping pre-clipping luminance grain fixed across chroma settings.
     *
     * Use Rec709Gamma24 for linear Rec.709 working values and AP0Linear for linear AP0.
     */
    static std::array<float, 3> composite_grain(const std::array<float, 3>& linear,
                                                const std::array<float, 3>& residual, float chroma,
                                                bool tonal_enabled = true, float shadows = 1.0f, float midtones = 1.0f,
                                                float highlights = 1.0f, Output output = Output::Rec709Gamma24);

    /**
     * @brief Empirical output look trim; does not modify measured density RMS.
     */
    static float grain_visibility(const std::array<float, 3>& linear, bool enabled = true, float shadows = 1.0f,
                                  float midtones = 1.0f, float highlights = 1.0f);

    /**
     * @brief Reads an image, applies input conversion and film rendering, and writes the selected output.
     *
     * @return False when image I/O, rendering or cancellation prevents completion; inspect error() for
     * details.
     */
    bool process(const std::string& input_filename, const std::string& output_filename, const FilmPipeline& pipeline,
                 const InputTransform& input_transform, const Settings& settings, const Progress& progress = Progress(),
                 const Cancel& cancel = Cancel());

    /**
     * @brief Returns the most recent load, preparation or processing error.
     */
    const std::string& error() const;

private:
    std::string error_;
};
