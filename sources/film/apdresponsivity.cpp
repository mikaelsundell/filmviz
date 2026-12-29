// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "apdresponsivity.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <stdexcept>

std::vector<ApdSample>
load_apd_responsivities(const std::string& resources)
{
    const auto path = std::filesystem::path(resources) / "densitometry" / "apd" / "st2065-2a-2020.json";
    std::ifstream input(path);
    if (!input)
        throw std::runtime_error("could not open Academy Printing Density responses: " + path.string());

    const auto document = nlohmann::json::parse(input);
    const auto& rows = document.at("samples");
    constexpr double first_wavelength = 360.0, wavelength_step = 2.0;
    constexpr std::size_t sample_count = 186;
    if (!rows.is_array() || rows.size() != sample_count)
        throw std::runtime_error("invalid Academy Printing Density wavelength grid");

    std::array<double, 3> integral = {};
    std::vector<ApdSample> result;
    result.reserve(sample_count);
    for (const auto& entry : rows) {
        const auto row = entry.get<std::array<double, 4>>();
        if (row[0] != first_wavelength + wavelength_step * result.size())
            throw std::runtime_error("invalid Academy Printing Density wavelength grid");

        ApdSample sample{ row[0], { row[1], row[2], row[3] } };
        for (std::size_t c = 0; c < integral.size(); ++c) {
            if (!std::isfinite(sample.response[c]) || sample.response[c] < 0.0)
                throw std::runtime_error("invalid Academy Printing Density response");
            integral[c] += sample.response[c] * wavelength_step;
        }
        result.push_back(sample);
    }
    for (double value : integral)
        if (!(value > 0) || !std::isfinite(value))
            throw std::runtime_error("invalid Academy Printing Density response integral");

    for (auto& sample : result)
        for (std::size_t c = 0; c < integral.size(); ++c)
            sample.response[c] /= integral[c];

    return result;
}
