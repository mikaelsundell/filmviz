// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "statusmdensitometer.h"
#include <cmath>
#include <iostream>
#include <nlohmann/json.hpp>
#include <stdexcept>

// JSON stdin/stdout bridge for offline hypotheses. No renderer policy changes.
int
main()
{
    try {
        nlohmann::json request, result;

        std::cin >> request;
        const auto grid = request.at("wavelengths").get<std::vector<float>>();

        if (grid.size() < 2)
            throw std::runtime_error("At least two increasing wavelengths required");

        std::array<double, 3> sums = { { 0, 0, 0 } };

        for (std::size_t i = 0; i < grid.size(); ++i) {
            if (!std::isfinite(grid[i]) || (i && grid[i] <= grid[i - 1]))
                throw std::runtime_error("Invalid wavelength grid");

            result["weights"].push_back({ StatusMDensitometer::weight(0, grid[i]),
                                          StatusMDensitometer::weight(1, grid[i]),
                                          StatusMDensitometer::weight(2, grid[i]) });

            for (int channel = 0; channel < 3; ++channel)
                sums[channel] += StatusMDensitometer::weight(channel, grid[i]);
        }

        for (double sum : sums)
            if (!std::isfinite(sum) || sum <= 0)
                throw std::runtime_error("Grid has no finite response in a Status-M channel");

        StatusMDensitometer meter;

        meter.prepare_grid(grid);
        result["measurements"] = nlohmann::json::array();

        if (request.contains("spectra")) {
            for (const auto& spectrum : request.at("spectra")) {
                SampledCurve curve;

                curve.x = grid;
                curve.y = spectrum.get<std::vector<float>>();

                if (curve.y.size() != grid.size())
                    throw std::runtime_error("Spectrum/grid length mismatch");

                for (float value : curve.y)
                    if (!std::isfinite(value))
                        throw std::runtime_error("Nonfinite density");

                result["measurements"].push_back(meter.measure(curve));
            }
        }

        std::cout << result.dump(2) << '\n';

        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';

        return 1;
    }
}
