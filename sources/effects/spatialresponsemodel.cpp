// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "spatialresponsemodel.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <limits>
#include <sstream>

namespace {

constexpr float kPi = 3.14159265358979323846f;

float
to_linear(float value, bool gamma24)
{
    return gamma24 ? std::pow(std::max(0.0f, value), 2.4f) : value;
}

float
from_linear(float value, bool gamma24)
{
    return gamma24 ? std::pow(std::max(0.0f, value), 1.0f / 2.4f) : value;
}

}  // namespace

bool
SpatialResponseModel::initialize(const std::array<SampledCurve, 3>& negative,
                                 const std::array<SampledCurve, 3>& print_data, bool no_print)
{
    negative_ = negative;
    print_ = print_data;
    valid_ = true;

    for (int c = 0; c < 3; ++c) {
        if (no_print)
            print_[c] = { { 0, 1000 }, { 1, 1 } };

        if ((!negative_[c].empty() && !negative_[c].valid_knots()) || (!print_[c].empty() && !print_[c].valid_knots()))
            valid_ = false;
    }

    negative_available_ = std::all_of(negative_.begin(), negative_.end(),
                                      [](const auto& c) { return c.valid_knots(); });

    print_available_ = std::all_of(print_.begin(), print_.end(), [](const auto& c) { return c.valid_knots(); });

    return valid_;
}

bool
SpatialResponseModel::valid() const
{
    return valid_;
}

float
SpatialResponseModel::response(const SampledCurve& curve, float cycles_per_mm)
{
    if (!curve.valid()) {
        return 1.0f;
    }

    if (cycles_per_mm <= 0.0f) {
        return 1.0f;
    }

    if (cycles_per_mm < curve.x.front()) {
        const float fraction = cycles_per_mm / curve.x.front();

        return 1.0f + fraction * (curve.y.front() - 1.0f);
    }

    return curve.sample(cycles_per_mm, curve.y.back());
}

std::vector<float>
SpatialResponseModel::kernel(int channel, int width, const Settings& settings) const
{
    const int radius = std::clamp(settings.kernel_radius, 1, 64);
    const int transform_size = 512;
    const int half = transform_size / 2;
    const int sampling_width = settings.sampling_width_pixels > 0 ? settings.sampling_width_pixels : width;
    const float pixels_per_mm = static_cast<float>(sampling_width) / settings.image_width_mm;
    const float nyquist = 0.5f * pixels_per_mm;
    std::vector<float> result(static_cast<std::size_t>(2 * radius + 1), 0.0f);

    for (int tap = -radius; tap <= radius; ++tap) {
        float value = 0.0f;

        for (int frequency_index = 0; frequency_index <= half; ++frequency_index) {
            const float frequency = nyquist * static_cast<float>(frequency_index) / static_cast<float>(half);
            const float negative_response
                = 1.0f + settings.negative_amount * (response(negative_[channel], frequency) - 1.0f);

            const float print_response = 1.0f + settings.print_amount * (response(print_[channel], frequency) - 1.0f);
            const float combined = std::max(0.0f, negative_response) * std::max(0.0f, print_response);
            const float endpoint_weight = frequency_index == 0 || frequency_index == half ? 1.0f : 2.0f;

            value += endpoint_weight * combined
                     * std::cos(2.0f * kPi * static_cast<float>(frequency_index * tap)
                                / static_cast<float>(transform_size));
        }

        value /= static_cast<float>(transform_size);

        const float window = 0.5f + 0.5f * std::cos(kPi * static_cast<float>(tap) / static_cast<float>(radius + 1));

        result[static_cast<std::size_t>(tap + radius)] = value * window;
    }

    float sum = 0.0f;

    for (float value : result) {
        sum += value;
    }

    if (std::abs(sum) <= std::numeric_limits<float>::epsilon()) {
        result.assign(result.size(), 0.0f);
        result[static_cast<std::size_t>(radius)] = 1.0f;
    }
    else {
        for (float& value : result) {
            value /= sum;
        }
    }

    return result;
}

bool
SpatialResponseModel::apply(std::vector<float>& rgb, int width, int height, const Settings& settings,
                            const Cancel& cancel) const
{
    if ((settings.negative_amount > 0 && !negative_available_) || (settings.print_amount > 0 && !print_available_))
        return false;
    if (!valid_ || width <= 0 || height <= 0 || settings.image_width_mm <= 0.0f || settings.negative_amount < 0.0f
        || settings.print_amount < 0.0f
        || rgb.size() != static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3u) {
        return false;
    }

    if (settings.negative_amount <= 0.0f && settings.print_amount <= 0.0f) {
        return true;
    }

    std::array<std::vector<float>, 3> kernels;

    if (!this->kernels(width, settings, kernels)) {
        return false;
    }

    const int radius = static_cast<int>(kernels[0].size() / 2u);
    std::vector<float> source(rgb.size());
    std::vector<float> horizontal(rgb.size(), 0.0f);

    for (std::size_t index = 0; index < rgb.size(); ++index) {
        source[index] = to_linear(rgb[index], settings.gamma24_encoded);
    }

    for (int y = 0; y < height; ++y) {
        if (cancel && cancel()) {
            return false;
        }

        for (int x = 0; x < width; ++x) {
            for (int channel = 0; channel < 3; ++channel) {
                float value = 0.0f;

                for (int tap = -radius; tap <= radius; ++tap) {
                    const int sample_x = std::clamp(x + tap, 0, width - 1);
                    const std::size_t index = (static_cast<std::size_t>(y) * static_cast<std::size_t>(width)
                                               + static_cast<std::size_t>(sample_x))
                                                  * 3u
                                              + static_cast<std::size_t>(channel);

                    value += source[index] * kernels[channel][static_cast<std::size_t>(tap + radius)];
                }

                horizontal[(static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x))
                               * 3u
                           + static_cast<std::size_t>(channel)]
                    = value;
            }
        }
    }

    for (int y = 0; y < height; ++y) {
        if (cancel && cancel()) {
            return false;
        }

        for (int x = 0; x < width; ++x) {
            for (int channel = 0; channel < 3; ++channel) {
                float value = 0.0f;

                for (int tap = -radius; tap <= radius; ++tap) {
                    const int sample_y = std::clamp(y + tap, 0, height - 1);
                    const std::size_t index = (static_cast<std::size_t>(sample_y) * static_cast<std::size_t>(width)
                                               + static_cast<std::size_t>(x))
                                                  * 3u
                                              + static_cast<std::size_t>(channel);

                    value += horizontal[index] * kernels[channel][static_cast<std::size_t>(tap + radius)];
                }

                const std::size_t index
                    = (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 3u
                      + static_cast<std::size_t>(channel);

                const float encoded = from_linear(value, settings.gamma24_encoded);

                rgb[index] = settings.clamp_output ? std::clamp(encoded, 0.0f, 1.0f) : encoded;
            }
        }
    }

    return true;
}
