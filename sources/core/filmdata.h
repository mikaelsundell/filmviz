// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file filmdata.h
 * @brief Defines sampled curves and shared film measurement records.
 */

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

/**
 * @brief Piecewise-linear sampled data with optional disjoint measured-support intervals.
 */
struct SampledCurve {
    std::vector<float> x;
    std::vector<float> y;

    /**
     * @brief Optional disjoint measured support; interpolation never bridges a gap.
     */
    std::vector<std::array<float, 2>> intervals;

    /**
     * @brief Reports whether either coordinate or value storage is empty.
     */
    bool empty() const { return x.empty() || y.empty(); }

    /**
     * @brief Checks matching nonempty coordinate and value storage.
     */
    bool valid() const { return !empty() && x.size() == y.size(); }

    /**
     * @brief Strict native/prepared curve validation.
     */
    bool valid_knots() const
    {
        if (!valid() || x.size() < 2)
            return false;

        for (std::size_t i = 0; i < x.size(); ++i) {
            if (!std::isfinite(x[i]) || !std::isfinite(y[i]) || (i && x[i] <= x[i - 1]))
                return false;
        }

        return true;
    }

    /**
     * @brief Interpolates within supported knots and returns outside_value beyond measured support.
     */
    float sample(float position, float outside_value = 0.0f) const
    {
        if (!valid()) {
            return outside_value;
        }

        if (position < x.front() || position > x.back()) {
            return outside_value;
        }

        if (!intervals.empty() && std::none_of(intervals.begin(), intervals.end(), [position](const auto& range) {
                return position >= range[0] && position <= range[1];
            }))
            return outside_value;

        const auto upper = std::lower_bound(x.begin(), x.end(), position);

        if (upper == x.begin()) {
            return y.front();
        }

        if (upper == x.end()) {
            return y.back();
        }

        const std::size_t i1 = static_cast<std::size_t>(upper - x.begin());

        const std::size_t i0 = i1 - 1;

        const float x0 = x[i0];
        const float x1 = x[i1];
        const float y0 = y[i0];
        const float y1 = y[i1];

        if (std::abs(x1 - x0) < 1e-12f) {
            return y0;
        }

        const float t = (position - x0) / (x1 - x0);

        return y0 + t * (y1 - y0);
    }
};

/**
 * @brief Native positive-film spectral basis plus a separately measured neutral.
 */
struct FilmSpectralDyeDensity {
    SampledCurve visual_neutral_density;
    SampledCurve cyan_density;
    SampledCurve magenta_density;
    SampledCurve yellow_density;
};

/**
 * @brief Per-record density and diffuse-RMS measurement curves for grain rendering.
 */
struct FilmGrainCurves {
    std::array<SampledCurve, 3> density;
    std::array<SampledCurve, 3> sigma;
};

/**
 * @brief Red-, green- and blue-record spectral sensitivity curves.
 */
struct FilmSpectralSensitivity {
    SampledCurve blue_sensitive_log;
    SampledCurve green_sensitive_log;
    SampledCurve red_sensitive_log;
};

/**
 * @brief Red-, green- and blue-record density curves over log exposure.
 */
struct FilmCharacteristicCurves {
    SampledCurve blue_density;
    SampledCurve green_density;
    SampledCurve red_density;
};

/**
 * @brief Linear integrated red-, green- and blue-record exposures.
 */
struct FilmExposure {
    float red = 0.0f;
    float green = 0.0f;
    float blue = 0.0f;
};

/**
 * @brief Base-10 log exposures in the stock characteristic-curve coordinates.
 */
struct FilmLogExposure {
    float red = 0.0f;
    float green = 0.0f;
    float blue = 0.0f;
};

/**
 * @brief Three density coordinates whose measurement or dye basis is defined by the calling stage.
 */
struct FilmDensity {
    float red = 0.0f;
    float green = 0.0f;
    float blue = 0.0f;
};

/**
 * @brief Per-record base-10 exposure offsets and the neutral reference exposures.
 */
struct FilmExposureBalance {
    float red_log_offset = 0.0f;
    float green_log_offset = 0.0f;
    float blue_log_offset = 0.0f;

    FilmExposure neutral_reference;
};
