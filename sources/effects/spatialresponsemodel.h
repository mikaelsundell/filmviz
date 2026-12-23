// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file spatialresponsemodel.h
 * @brief Applies measured negative and print MTF responses in image space.
 */

#include "filmdata.h"

#include <array>
#include <functional>
#include <string>
#include <vector>

/**
 * @class SpatialResponseModel
 * @brief Applies the cascaded, measured negative and print modulation-transfer
 * responses to an image. The source MTFs are expressed in cycles/mm; the
 * active image width supplies the physical-to-pixel mapping.
 */
class SpatialResponseModel {
public:
    /**
     * @brief Cancellation callback; returning true requests that processing stop.
     */
    using Cancel = std::function<bool()>;

    /**
     * @brief Physical image-width and MTF-strength settings used to derive image-space kernels.
     */
    struct Settings {
        float image_width_mm = 24.89f;
        float negative_amount = 0.0f;
        float print_amount = 0.0f;
        int kernel_radius = 24;
        int sampling_width_pixels = 0;
        bool gamma24_encoded = false;
        // Signed linear grain residuals must survive filtering until compositing.
        bool clamp_output = true;
    };

    /**
     * @brief Loads negative and print MTF curves, optionally omitting the print response.
     */
    bool initialize(const std::array<SampledCurve, 3>& negative, const std::array<SampledCurve, 3>& print_data,
                    bool no_print = false);

    /**
     * @brief Reports whether measured spatial-response data have been initialized.
     */
    bool valid() const;

    /**
     * @brief Filters RGB image data with the selected measured response and optional cancellation.
     */
    bool apply(std::vector<float>& rgb, int width, int height, const Settings& settings,
               const Cancel& cancel = Cancel()) const;

    /**
     * @brief Builds the per-channel image-space kernels for the supplied image width and settings.
     */
    bool kernels(int width, const Settings& settings, std::array<std::vector<float>, 3>& result) const
    {
        if ((settings.negative_amount > 0 && !negative_available_) || (settings.print_amount > 0 && !print_available_))
            return false;
        if (!valid_ || width <= 0 || settings.image_width_mm <= 0.0f || settings.negative_amount < 0.0f
            || settings.print_amount < 0.0f) {
            return false;
        }

        for (int channel = 0; channel < 3; ++channel) {
            result[channel] = kernel(channel, width, settings);
        }

        return true;
    }

private:
    static float response(const SampledCurve& curve, float cycles_per_mm);

    std::vector<float> kernel(int channel, int width, const Settings& settings) const;

    std::array<SampledCurve, 3> negative_;
    std::array<SampledCurve, 3> print_;
    bool valid_ = false;
    bool negative_available_ = false, print_available_ = false;
};
