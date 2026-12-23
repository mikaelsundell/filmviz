// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file filmvizsplitcache.h
 * @brief Host-side parameters for the split-cache tables shared by the Metal and OpenCL backends.
 *
 * The split cache replaces three control-independent stages of the direct kernel with tables:
 * negative exposure over AP0 chromaticity, Status-M density calibration and Status-A print
 * coordinate calibration (2393/5386). See ofx/PERFORMANCE.md for the measured error bounds.
 */

#include "filmdirectdata.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

/**
 * @brief Host mirror of the kernel's SplitCacheParams; float4 fields keep the layouts identical.
 */
struct FilmvizSplitCacheParams {
    float chromaticity[4] = { 0, 0, 0, 0 };
    float density_minimum[4] = { 0, 0, 0, 0 };
    float density_maximum[4] = { 0, 0, 0, 0 };
    std::uint32_t negative_size = 0;
    std::uint32_t calibration_size = 0;
    float edge_band = 0;
    float luminance_floor = 0;
    float print_minimum[4] = { 0, 0, 0, 0 };
    float print_maximum[4] = { 0, 0, 0, 0 };
    // x: print table size; y: first row/slice of a table-build slab; z/w: first and end iteration
    // of a resumable print-solve pass. y/z/w are zero when rendering.
    std::uint32_t print_info[4] = { 0, 0, 0, 0 };
};
static_assert(sizeof(FilmvizSplitCacheParams) == 112, "FilmvizSplitCacheParams layout must match the kernels");

// Table sizes and fallback bands, chosen from measurements on ARRI LogC3 reference frames across
// colour, reversal and monochrome stocks (see ofx/PERFORMANCE.md).
constexpr std::uint32_t kFilmvizSplitNegativeSize = 2048;
constexpr std::uint32_t kFilmvizSplitCalibrationSize = 129;
constexpr std::uint32_t kFilmvizSplitPrintSize = 65;
constexpr float kFilmvizSplitChromaticityMinimum = -0.25f;
constexpr float kFilmvizSplitChromaticityMaximum = 1.25f;
constexpr float kFilmvizSplitEdgeBand = 0.01f;
constexpr float kFilmvizSplitLuminanceFloor = 0.01f;
constexpr float kFilmvizSplitDensityPadding = 0.05f;

// Table builds are submitted in slabs (rows of the 2D table, slices of the cubes) so that no single
// GPU submission runs long: macOS discards Metal command buffers that impact interactivity, and a
// discarded or hung table build can take the host application's GPU work down with it. The print
// solve is long per cell (up to 64 bounded Gauss-Newton iterations over 1,312-2,528 integration
// points), so slab size alone cannot bound it: each print slab is also run as resumable passes of
// kFilmvizSplitPrintIterationChunk iterations, keeping enough cells per submission to fill the GPU.
// The result is identical to one uninterrupted solve per cell.
constexpr std::uint32_t kFilmvizSplitNegativeSlab = 32;
// Calibration slabs count rows of the cube's n*n rows (half a slice), not slices.
constexpr std::uint32_t kFilmvizSplitCalibrationSlab = 64;
constexpr std::uint32_t kFilmvizSplitPrintSlab = 13;
// Iteration limit of the print coordinate solve (calibrate_print) and the passes it is built in.
constexpr std::uint32_t kFilmvizSplitPrintIterations = 64;
constexpr std::uint32_t kFilmvizSplitPrintIterationChunk = 1;

/**
 * @brief Sets the negative exposure table's chromaticity domain, size and exact-fallback bands.
 */
inline void
filmviz_split_negative_domain(FilmvizSplitCacheParams& split)
{
    split.chromaticity[0] = split.chromaticity[1] = kFilmvizSplitChromaticityMinimum;
    split.chromaticity[2] = split.chromaticity[3] = kFilmvizSplitChromaticityMaximum;
    split.negative_size = kFilmvizSplitNegativeSize;
    split.edge_band = kFilmvizSplitEdgeBand;
    split.luminance_floor = kFilmvizSplitLuminanceFloor;
}

/**
 * @brief Sets the Status-M density cube to span the negative characteristic curves after push/pull.
 *
 * Push/pull scales contrast about the reference density, so the cube follows it. Five percent
 * padding covers interpolation at the curve ends; densities outside use the exact solve.
 */
inline void
filmviz_split_calibration_domain(const FilmDirectData& data, float push_pull_stops, FilmvizSplitCacheParams& split)
{
    const float contrast = std::exp2(0.2f * push_pull_stops);

    for (int c = 0; c < 3; ++c) {
        const auto& curve = data.negative_characteristic[c];
        float low = std::numeric_limits<float>::max(), high = -low;

        for (std::uint32_t i = 0; i < curve.count; ++i) {
            const float density = data.characteristic_points[2u * (curve.offset + i) + 1u];
            low = std::min(low, density);
            high = std::max(high, density);
        }

        const float reference = data.reference_negative_density[c];
        const float a = reference + contrast * (low - reference);
        const float b = reference + contrast * (high - reference);
        const float padding = kFilmvizSplitDensityPadding * std::max(b - a, 1e-3f);

        split.density_minimum[c] = a - padding;
        split.density_maximum[c] = b + padding;
    }
    split.calibration_size = kFilmvizSplitCalibrationSize;
}

/**
 * @brief Sets the Status-A print density cube to span the three print characteristic curves.
 */
inline void
filmviz_split_print_domain(const FilmDirectData& data, FilmvizSplitCacheParams& split)
{
    for (int c = 0; c < 3; ++c) {
        const auto& curve = data.print_characteristic[c];
        float low = std::numeric_limits<float>::max(), high = -low;

        for (std::uint32_t i = 0; i < curve.count; ++i) {
            const float density = data.characteristic_points[2u * (curve.offset + i) + 1u];
            low = std::min(low, density);
            high = std::max(high, density);
        }

        const float padding = kFilmvizSplitDensityPadding * std::max(high - low, 1e-3f);

        split.print_minimum[c] = low - padding;
        split.print_maximum[c] = high + padding;
    }
    split.print_info[0] = kFilmvizSplitPrintSize;
}
