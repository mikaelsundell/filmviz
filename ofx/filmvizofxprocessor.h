// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file filmvizofxprocessor.h
 * @brief Adapts film settings and image frames to the OFX processing pipeline.
 */

#include "filmcolorresponse.h"
#include "filmdata.h"
#include "filmformat.h"
#include "lensmodel.h"
#include "negativeprofile.h"
#include "printprofile.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

class FilmPipeline;
class InputTransform;
class Lut3D;

/**
 * @brief Host-owned CPU image data, pixel bounds and row stride in bytes.
 */
struct FilmvizOfxFrame {
    int x1 = 0;
    int y1 = 0;
    int x2 = 0;
    int y2 = 0;
    std::ptrdiff_t row_bytes = 0;
    float* data = nullptr;
};

/**
 * @brief Live host controls and stock selections used to configure OFX rendering.
 */
struct FilmvizOfxRenderSettings {
    std::string negative_profile;  // Resolved from the selected resource inventory.
    std::string print_profile;

    int input_profile = 0;
    int output_profile = 1;
    int lut_size = 33;
    int threads = 0;

    float exposure_stops = 0.0f;
    float negative_flash_percent = 0.0f;
    float print_flash_percent = 0.0f;
    float push_pull_stops = 0.0f;
    float color_density = 0.0f;
    float color_depth = FilmColorResponse::standard_color_depth;
    FilmColorResponse::Tuning color_response;
    float middle_gray = 0.18f;
    float printer_temperature = 3200.0f;

    float negative_bleach_bypass = 0.0f;
    float print_bleach_bypass = 0.0f;

    float printer_light_red = 25.0f;
    float printer_light_green = 25.0f;
    float printer_light_blue = 25.0f;
    float printer_light_master = 0.0f;

    std::string film_format = FilmFormatCatalog::default_format().identifier;
    float image_width_mm = FilmFormatCatalog::default_format().image_width_mm;
    float negative_mtf_amount = 0.0f;
    float print_mtf_amount = 0.0f;

    bool grain_enabled = false;
    float negative_grain = 0.0f;
    float print_grain = 0.0f;
    float grain_size = 1.0f;  // Size multiplier: 1px at 2048px-wide Super 35.
    float grain_chroma = 1.0f;
    bool grain_tonal_enabled = true;
    float grain_shadows = 1.0f;
    float grain_midtones = 1.0f;
    float grain_highlights = 1.0f;

    std::uint32_t grain_seed = 1u;

    bool halation_enabled = false;
    float halation_strength = 0.0f;
    float halation_radius = 12.0f;
    float halation_threshold = 0.7f;

    LensModel::Settings lens;

    /**
     * Split-cache rendering (Metal and OpenCL): negative exposure, density calibration and
     * Status-A print coordinate calibration are read from per-stock tables built on the GPU from
     * the exact model, with exact fallback where interpolation is unreliable. Output is close to,
     * but not identical with, exact rendering. The OFX plug-in always enables it; the default
     * (false) is the exact reference path used by tests, the benchmark and the Python preview.
     * The CPU pipeline ignores it.
     */
    bool fast_playback = false;

    /**
     * @brief Compares all state contributing to the render/cache identity.
     */
    bool operator==(const FilmvizOfxRenderSettings& other) const;

    /**
     * @brief Reports whether render settings differ.
     */
    bool operator!=(const FilmvizOfxRenderSettings& other) const { return !(*this == other); }
};


/**
 * @brief Prepared transform and film data exposed to GPU adapters.
 */
struct FilmvizOfxGpuSnapshot {
    std::uint64_t revision = 0;
    std::uint64_t transform_hash = 0;
    int lut_size = 0;
    int input_profile = 0;
    int output_profile = 1;

    std::vector<float> color_lut_rgba;
    std::vector<float> grain_negative_rgba;
    std::vector<float> grain_print_rgba;

    std::vector<float> negative_exposure_lut_rgba;
    std::vector<float> halation_lut_rgba;
    std::vector<float> halation_grain_negative_rgba;
    std::vector<float> halation_grain_print_rgba;

    std::array<float, 3> halation_log_min = { { 0.0f, 0.0f, 0.0f } };
    std::array<float, 3> halation_log_max = { { 1.0f, 1.0f, 1.0f } };
    bool halation_available = false;
};

/**
 * @class FilmvizOfxProcessor
 * @brief Adapts film settings and image frames to the OFX processing pipeline.
 */
class FilmvizOfxProcessor {
public:
    /**
     * @brief Host abort callback; returning true requests render cancellation.
     */
    using Abort = std::function<bool()>;

    /**
     * @brief Creates a FilmvizOfxProcessor instance.
     */
    FilmvizOfxProcessor();

    /**
     * @brief Releases resources owned by the FilmvizOfxProcessor instance.
     */
    ~FilmvizOfxProcessor();

    /**
     * @brief Disables copying because this object owns noncopyable processing state.
     */
    FilmvizOfxProcessor(const FilmvizOfxProcessor&) = delete;

    /**
     * @brief Disables assignment because this object owns noncopyable processing state.
     */
    FilmvizOfxProcessor& operator=(const FilmvizOfxProcessor&) = delete;

    /**
     * @brief Resolves resources and prepares cached processing state for the requested host settings.
     *
     * @return False with an explanatory error when configuration fails.
     */
    bool configure(const FilmvizOfxRenderSettings& settings, const std::string& resources_directory,
                   std::string& error);

    /**
     * @brief True when this instance can use the requested immutable transform
     * without a cache lookup or rebuild. Runtime-only controls are ignored.
     */
    bool has_transform(const FilmvizOfxRenderSettings& settings, const std::string& resources_directory) const;

    /**
     * @brief Processes the requested CPU image rectangle, checking the supplied abort callback.
     *
     * @return False with an explanatory error when rendering cannot complete.
     */
    bool render(const FilmvizOfxFrame& source, const FilmvizOfxFrame& destination, int render_x1, int render_y1,
                int render_x2, int render_y2, double time, const Abort& abort, std::string& error);

    /**
     * @brief Returns the revision identifying the processor's current cached state.
     */
    std::uint64_t cache_revision() const;

    /**
     * @brief Copies prepared processing state for GPU configuration, reporting errors on failure.
     */
    bool gpu_snapshot(FilmvizOfxGpuSnapshot& snapshot, std::string& error);

    /**
     * @brief Write the currently configured transform to a persistent OFX cache.
     * Used by the build-time pregenerator and available for diagnostics.
     */
    bool write_prebaked_cache(const std::string& directory, bool include_negative_exposure, std::string& error);

    /**
     * @brief Returns the persistent cache name for the configured pointwise transform.
     */
    std::string transform_cache_name() const;

private:
    struct Cache;

    mutable std::mutex mutex_;
    std::shared_ptr<Cache> cache_;
    FilmvizOfxRenderSettings settings_;
    std::uint64_t revision_ = 0;
};

/**
 * @brief Export the deterministic color transform only (no spatial/image effects).
 */
bool
filmviz_export_cube(const FilmvizOfxRenderSettings& settings, const std::string& resources, const std::string& filename,
                    int size, std::string& error);
