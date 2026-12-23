// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "filmpipeline.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>

int
main()
{
    FilmPipeline::Settings settings;
    settings.resources_directory = FILMVIZ_TEST_RESOURCE_DIR;
    settings.negative_profile = "trix7266";
    settings.print_profile = "none";
    FilmPipeline pipeline;
    if (!pipeline.initialize(settings))
        return 1;
    // Includes nonpositive Y, negative channels and the near-black violet
    // branch. No source picture or old rendered values are needed as an oracle.
    const std::array<float, 3> colours[] = { { .18f, .18f, .18f },
                                             { .42f, .16f, .07f },
                                             { .04f, .12f, .48f },
                                             { .00190323f, .000339537f, .00250102f },
                                             { .000522895f, -.000190096f, .000795467f },
                                             { 0, 0, .1f },
                                             { -.01f, .08f, .1f } };
    double worst = 0;
    for (auto rgb : colours) {
        SampledCurve reference;
        if (!pipeline.scene_factor(rgb, reference))
            return 1;
        FilmExposure exposure;
        if (!pipeline.negative_exposure(rgb, exposure))
            return 1;
        for (int stops : { -16, -10, -4, 0, 4, 10 }) {
            auto input = rgb;
            for (auto& c : input)
                c = std::ldexp(c, stops);
            SampledCurve factor;
            if (!pipeline.scene_factor(input, factor) || factor.x != reference.x)
                return 1;
            for (std::size_t i = 0; i < factor.y.size(); ++i) {
                const double expected = std::ldexp(reference.y[i], stops);
                const double delta = std::abs(factor.y[i] - expected);
                const double allowance = 8 * std::numeric_limits<float>::epsilon()
                                         * std::max(std::abs(expected), double(std::numeric_limits<float>::min()));
                worst = std::max(worst, delta / std::max(std::abs(expected), 1e-30));
                if (!std::isfinite(factor.y[i]) || delta > allowance) {
                    std::cerr << "Exposure-dependent spectral shape at " << stops << " stops / " << factor.x[i]
                              << " nm\n";
                    return 1;
                }
            }
        }
    }
    std::cout << "Shadow/HDR spectral homogeneity; worst relative error=" << worst << '\n';
}
