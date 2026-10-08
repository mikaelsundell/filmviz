// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell.

#include "monochromeprintmodel.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

bool
MonochromePrintModel::load(const std::string& filename, float middle_gray)
{
    characteristic_ = {};
    std::ifstream file(filename);
    std::string line;
    if (!file || !std::getline(file, line) || !(middle_gray > 0.0f && middle_gray < 1.0f)) return false;
    while (std::getline(file, line)) {
        std::stringstream row(line);
        std::string x_text, y_text;
        if (!std::getline(row, x_text, ',') || !std::getline(row, y_text, ',')) continue;
        try {
            const float x = std::stof(x_text);
            const float y = std::stof(y_text);
            if (!std::isfinite(x) || !std::isfinite(y) || y < 0.0f
                || (!characteristic_.x.empty()
                    && (x <= characteristic_.x.back() || y < characteristic_.y.back()))) return false;
            characteristic_.x.push_back(x);
            characteristic_.y.push_back(y);
        } catch (...) {
            return false;
        }
    }
    if (characteristic_.x.size() < 2) return false;
    minimum_density_ = characteristic_.y.front();
    const float target_density = minimum_density_ - std::log10(middle_gray);
    if (target_density <= minimum_density_ || target_density >= characteristic_.y.back()) return false;
    const auto upper = std::lower_bound(characteristic_.y.begin(), characteristic_.y.end(), target_density);
    const auto i = static_cast<std::size_t>(upper - characteristic_.y.begin());
    if (i == 0 || characteristic_.y[i] == characteristic_.y[i - 1]) return false;
    const float fraction = (target_density - characteristic_.y[i - 1])
                           / (characteristic_.y[i] - characteristic_.y[i - 1]);
    reference_log_exposure_ = characteristic_.x[i - 1]
                              + fraction * (characteristic_.x[i] - characteristic_.x[i - 1]);
    return true;
}

float
MonochromePrintModel::density(float negative_density, float reference_negative_density,
                              float printer_light_blue, float printer_light_master,
                              float flash_percent) const
{
    const float relative_exposure = std::pow(10.0f, reference_negative_density - negative_density);
    const float flashed_exposure = relative_exposure + flash_percent * 0.01f;
    const float log_exposure = reference_log_exposure_ + std::log10(std::max(flashed_exposure, 1e-20f))
                               + (printer_light_blue + printer_light_master - 25.0f) * 0.025f;
    return characteristic_.sample(std::clamp(log_exposure, characteristic_.x.front(),
                                             characteristic_.x.back()));
}

float
MonochromePrintModel::viewed_signal(float print_density) const
{
    return std::pow(10.0f, -(print_density - minimum_density_));
}
