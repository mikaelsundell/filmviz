// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "rgb2spec_reference.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <vector>

using Rgb2SpecReference::cost;
using Rgb2SpecReference::RGB;

int
main()
{
    try {
        const std::string file = std::string(FILMVIZ_TEST_RESOURCE_DIR) + "/spectral/reconstruction/ACES2065_1.spec";

        std::unique_ptr<RGB2Spec, decltype(&rgb2spec_free)> model(rgb2spec_load(file.c_str()), rgb2spec_free);

        if (!model || !model->nfine)
            throw std::runtime_error("Missing forward-model fixture");

        std::vector<std::array<float, 3>> probes;

        for (int r = 0; r <= 8; ++r)
            for (int g = 0; g <= 8; ++g)
                for (int b = 0; b <= 8; ++b)
                    probes.push_back({ r / 8.0f, g / 8.0f, b / 8.0f });

        for (float r : { 0.f, .02f, .18f, .5f, 1.f })
            for (float g : { 0.f, .02f, .18f, .5f, 1.f })
                for (float b : { 0.f, .02f, .18f, .5f, 1.f })
                    probes.push_back({ r, g, b });

        unsigned improved = 0;
        double worst_increase = 0, worst_change = 0;

        for (auto rgb : probes) {
            float lookup[3], refined[3];

            rgb2spec_fetch(model.get(), rgb.data(), lookup);
            rgb2spec_fetch_opt(model.get(), rgb.data(), refined);

            const RGB target = { rgb[0], rgb[1], rgb[2] };
            const double before = cost(*model, lookup, target), after = cost(*model, refined, target);

            worst_increase = std::max(worst_increase, (after - before) / (1 + before));

            if (after > before + 64 * std::numeric_limits<float>::epsilon() * (1 + before))
                throw std::runtime_error("Independent forward error increased");

            improved += after < before - 64 * std::numeric_limits<float>::epsilon() * (1 + before);

            if (rgb[0] == rgb[1] && rgb[1] == rgb[2] && std::memcmp(lookup, refined, sizeof(lookup)))
                throw std::runtime_error("Analytic neutral changed");

            for (float nm = 360; nm <= 830; nm += 1) {
                const double change = std::abs(rgb2spec_eval_precise(lookup, nm) - rgb2spec_eval_precise(refined, nm));

                worst_change = std::max(worst_change, change);

                if (change > .501)
                    throw std::runtime_error("Published step escaped the unit latent trust region");
            }
        }

        if (!improved)
            throw std::runtime_error("Refinement was disabled rather than conditioned");

        std::cout << probes.size() << " independent forward checks; improved=" << improved
                  << " worst normalized cost increase=" << worst_increase << " spectral step=" << worst_change << '\n';

        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
