// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file filmviz_metal_preview.h
 * @brief Exposes Metal image previews and scope samples to the Python adapter.
 */

#include "filmvizofxprocessor.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

/**
 * @brief Preview dimensions, display RGB bytes, floating scope RGB and Metal allocation counters.
 */
struct FilmvizMetalPreviewResult {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> display_rgb;
    std::vector<float> scope_rgb;
    std::size_t metal_bytes_before = 0;
    std::size_t metal_bytes_configured = 0;
    std::size_t metal_bytes_submitted = 0;
    std::size_t metal_bytes_fenced = 0;
};

/**
 * @class FilmvizMetalPreview
 * @brief Exposes Metal image previews and scope samples to the Python adapter.
 */
class FilmvizMetalPreview {
public:
    struct Impl;

    /**
     * @brief Creates a FilmvizMetalPreview instance.
     */
    FilmvizMetalPreview();

    /**
     * @brief Releases resources owned by the FilmvizMetalPreview instance.
     */
    ~FilmvizMetalPreview();

    /**
     * @brief Disables copying because this object owns noncopyable processing state.
     */
    FilmvizMetalPreview(const FilmvizMetalPreview&) = delete;

    /**
     * @brief Disables assignment because this object owns noncopyable processing state.
     */
    FilmvizMetalPreview& operator=(const FilmvizMetalPreview&) = delete;

    /**
     * @brief Reports whether the Metal preview backend is available.
     */
    static bool available();

    /**
     * @brief Invalidates cached runtime profiles before the next preview render.
     */
    void invalidate_profiles();

    /**
     * @brief Returns the Metal device allocation count in bytes.
     */
    std::size_t metal_allocated_bytes() const;

    /**
     * @brief Loads an input image and renders a size-limited Metal preview with scope samples.
     *
     * @return False with an explanatory error when loading or rendering fails.
     */
    bool render(const std::string& input_filename, const std::string& resources_directory,
                const FilmvizOfxRenderSettings& settings, int max_dimension, double time,
                FilmvizMetalPreviewResult& result, std::string& error);

private:
    std::unique_ptr<Impl> impl_;
};
