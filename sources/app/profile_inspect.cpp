// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "compactfilmprofile.h"
#include "filmstock.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <stdexcept>

namespace {
using Clock = std::chrono::steady_clock;
std::string
json_string(const std::string& value)
{
    std::string out = "\"";

    for (unsigned char c : value) {
        if (c == '"' || c == '\\')
            out += std::string("\\") + static_cast<char>(c);
        else if (c < 32) {
            constexpr const char* hex = "0123456789abcdef";

            out += std::string("\\u00") + hex[c >> 4] + hex[c & 15];
        }
        else
            out += static_cast<char>(c);
    }

    return out + '"';
}

double
elapsed_us(Clock::time_point start)
{
    return std::chrono::duration<double, std::micro>(Clock::now() - start).count();
}

double
median(std::vector<double> values)
{
    std::sort(values.begin(), values.end());

    const auto middle = values.size() / 2;

    return values.size() % 2 ? values[middle] : (values[middle - 1] + values[middle]) * 0.5;
}
}  // namespace

int
main(int argc, char** argv)
{
    try {
        if (argc < 2)
            throw std::runtime_error("usage: filmviz_profile_inspect asset.fvprofile [--iterations N] [--dump-curves] "
                                     "");

        std::string package = argv[1];
        int iterations = 1;
        bool dump = false;

        for (int i = 2; i < argc; ++i) {
            const std::string option = argv[i];

            if (option == "--dump-curves") {
                dump = true;
                continue;
            }

            if (i + 1 == argc)
                throw std::runtime_error("missing value for " + option);

            const std::string value = argv[++i];

            if (option == "--iterations")
                iterations = std::stoi(value);
            else
                throw std::runtime_error("unknown option: " + option);
        }

        if (iterations < 1 || iterations > 10000)
            throw std::runtime_error("iterations must be 1..10000");

        CompactFilmProfile profile;
        std::vector<double> load_times;

        for (int i = 0; i < iterations; ++i) {
            const auto start = Clock::now();

            if (!profile.load(package))
                throw std::runtime_error(profile.error());

            load_times.push_back(elapsed_us(start));
        }

        std::size_t points = 0;

        for (const auto& s : profile.series())
            points += s.x.size();

        std::cout << std::setprecision(17) << "{\"id\":" << json_string(profile.id())
                  << ",\"source_status\":" << json_string(profile.source_status())
                  << ",\"renderer_status\":\"not_evaluated_by_asset_inspector\",\"series_count\":"
                  << profile.series().size() << ",\"point_count\":" << points
                  << ",\"package_bytes\":" << profile.file_bytes() << ",\"iterations\":" << iterations
                  << ",\"first_load_us\":" << load_times.front() << ",\"load_us_median\":" << median(load_times)
                  << ",\"load_scope\":\"whole file, typed numeric decode, opaque metadata; OS cache uncontrolled\"";

        if (dump) {
            std::cout << ",\"curves\":[";

            bool first = true;

            for (const auto& s : profile.series()) {
                if (!first)
                    std::cout << ',';

                first = false;

                std::cout << "{\"group\":" << json_string(s.group_id) << ",\"variant\":" << json_string(s.variant_id)
                          << ",\"id\":" << json_string(s.id) << ",\"record\":" << json_string(s.record)
                          << ",\"samples\":[";

                for (std::size_t i = 0; i < s.x.size(); ++i) {
                    if (i)
                        std::cout << ',';

                    std::cout << '[' << s.x[i] << ',' << s.y[i] << ']';
                }

                std::cout << "],\"interior_samples\":[";

                bool first_interior = true;

                if (s.interpolation == "linear_in_stored_coordinates") {
                    for (std::size_t i = 1; i < s.x.size(); ++i) {
                        for (double t : { 0.25, 0.5, 0.75 }) {
                            const double position = s.x[i - 1] + t * (s.x[i] - s.x[i - 1]);
                            float value = 0;

                            if (!s.sample(position, value))
                                throw std::runtime_error("interior sampling failed");

                            if (!first_interior)
                                std::cout << ',';

                            first_interior = false;

                            std::cout << '[' << position << ',' << value << ']';
                        }
                    }
                }

                std::cout << ']';

                CompactFilmProfile::Grid grid;

                if (s.x_quantity == "wavelength" && s.x_unit == "nm" && s.resample(380, 700, 5, grid)) {
                    std::cout << ",\"spectral_grid\":[";

                    for (std::size_t i = 0; i < grid.positions.size(); ++i) {
                        if (i)
                            std::cout << ',';

                        std::cout << '[' << grid.positions[i] << ',';

                        if (grid.measured_support[i])
                            std::cout << grid.values[i];
                        else
                            std::cout << "null";

                        std::cout << ',' << int(grid.measured_support[i]) << ']';
                    }

                    std::cout << ']';
                }

                std::cout << '}';
            }

            std::cout << ']';
        }

        std::cout << "}\n";

        return 0;
    } catch (const std::exception& error) {
        std::cerr << "profile inspection failed: " << error.what() << '\n';

        return 1;
    }
}
