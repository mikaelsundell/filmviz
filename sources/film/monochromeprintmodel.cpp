// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "monochromeprintmodel.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

bool
MonochromePrintModel::initialize(const SampledCurve& characteristic, float middle_gray)
{
    const SampledCurve candidate = characteristic;

    characteristic_ = {};
    minimum_density_ = 0.0f;
    reference_log_exposure_ = 0.0f;

    if (!candidate.valid_knots() || !std::isfinite(middle_gray) || middle_gray <= 0.0f || middle_gray >= 1.0f)
        return false;

    for (float density : candidate.y)
        if (density < 0)
            return false;

    characteristic_ = candidate;
    minimum_density_ = *std::min_element(candidate.y.begin(), candidate.y.end());

    const float target_density = minimum_density_ - std::log10(middle_gray);
    bool found = false;

    for (std::size_t i = 1; i < candidate.y.size(); ++i) {
        if (candidate.y[i] <= candidate.y[i - 1] || target_density < candidate.y[i - 1]
            || target_density > candidate.y[i])
            continue;

        const float fraction = (target_density - candidate.y[i - 1]) / (candidate.y[i] - candidate.y[i - 1]);

        reference_log_exposure_ = candidate.x[i - 1] + fraction * (candidate.x[i] - candidate.x[i - 1]);
        found = true;
        break;
    }

    if (!found) {
        characteristic_ = {};

        return false;
    }

    return true;
}

float
MonochromePrintModel::density(float negative_density, float reference_negative_density, float printer_light_blue,
                              float printer_light_master, float flash_percent) const
{
    const float relative_exposure = std::pow(10.0f, reference_negative_density - negative_density);
    const float flashed_exposure = relative_exposure + flash_percent * 0.01f;
    const float log_exposure = reference_log_exposure_ + std::log10(std::max(flashed_exposure, 1e-20f))
                               + (printer_light_blue + printer_light_master - 25.0f) * 0.025f;

    return characteristic_.sample(std::clamp(log_exposure, characteristic_.x.front(), characteristic_.x.back()));
}

float
MonochromePrintModel::viewed_signal(float print_density) const
{
    return std::pow(10.0f, -(print_density - minimum_density_));
}
