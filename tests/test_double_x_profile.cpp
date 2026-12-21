// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "filmpipeline.h"
#include "negativeprofile.h"

#include <cmath>
#include <iostream>

int
main()
{
    const auto* profile = NegativeProfileCatalog::find("double-x-5222");
    const auto* nine_minute = NegativeProfileCatalog::find("double-x-5222-d96-9m");

    if (!profile || !profile->monochrome || !nine_minute || !nine_minute->monochrome || nine_minute->variant.empty())
        return 1;

    FilmPipeline::Settings settings;

    settings.resources_directory = "resources";
    settings.negative_profile = profile->identifier;
    settings.print_profile = "none";

    FilmPipeline pipeline;

    if (!pipeline.initialize(settings)) {
        std::cerr << pipeline.error() << '\n';

        return 1;
    }

    if (pipeline.settings().print_profile != "none" || pipeline.negative_density_calibration())
        return 1;

    const auto dark = pipeline.process({ { 0.04f, 0.04f, 0.04f } });
    const auto black = pipeline.process({ { 0.0f, 0.0f, 0.0f } });
    const auto gray = pipeline.process({ { 0.18f, 0.18f, 0.18f } });
    const auto bright = pipeline.process({ { 0.8f, 0.8f, 0.8f } });

    if (!black.valid || !dark.valid || !gray.valid || !bright.valid
        || !(dark.ap0[0] < gray.ap0[0] && gray.ap0[0] < bright.ap0[0]))
        return 1;

    if (black.ap0[0] < 0.04f || black.ap0[0] > 0.05f || std::abs(gray.ap0[0] - 0.18f) > 1e-4f)
        return 1;
    // The selected 6.5-minute trace has about 0.82 density at the
    // provisional zero-stop anchor. The 9-minute line is appreciably higher.
    if (std::abs(gray.negative_status_m_density.red - 0.824f) > 0.04f)
        return 1;
    for (const auto& sample : { dark, gray, bright }) {
        if (std::abs(sample.ap0[0] - sample.ap0[1]) > 1e-6f || std::abs(sample.ap0[1] - sample.ap0[2]) > 1e-6f)
            return 1;
    }

    FilmDirectData direct;

    if (!pipeline.direct_data(direct) || !direct.valid())
        return 1;

    settings.printer_light_red = 49.0f;
    settings.print_flash_percent = 18.0f;
    settings.print_bleach_bypass = 1.0f;

    FilmPipeline changed;

    if (!changed.initialize(settings))
        return 1;

    const auto comparison = changed.process({ { 0.18f, 0.18f, 0.18f } });

    if (!comparison.valid || std::abs(comparison.ap0[0] - gray.ap0[0]) > 1e-6f)
        return 1;

    FilmPipeline::Settings measured_nine_settings;

    measured_nine_settings.resources_directory = settings.resources_directory;
    measured_nine_settings.negative_profile = nine_minute->identifier;
    measured_nine_settings.print_profile = "none";

    FilmPipeline measured_nine;

    if (!measured_nine.initialize(measured_nine_settings))
        return 1;

    const auto nine_gray = measured_nine.process({ { 0.18f, 0.18f, 0.18f } });
    const auto nine_shadow = measured_nine.process({ { 0.045f, 0.045f, 0.045f } });
    const auto six_shadow = pipeline.process({ { 0.045f, 0.045f, 0.045f } });
    const auto nine_highlight = measured_nine.process({ { 0.72f, 0.72f, 0.72f } });
    const auto six_highlight = pipeline.process({ { 0.72f, 0.72f, 0.72f } });

    if (!nine_gray.valid || !nine_shadow.valid || !six_shadow.valid || !nine_highlight.valid || !six_highlight.valid
        || std::abs(nine_gray.negative_status_m_density.red - 1.086f) > 0.04f
        || !(nine_shadow.ap0[0] < six_shadow.ap0[0]) || !(nine_highlight.ap0[0] > six_highlight.ap0[0]))
        return 1;

    settings.push_pull_stops = -1.093f;

    FilmPipeline pulled;

    if (!pulled.initialize(settings))
        return 1;

    const auto pulled_black = pulled.process({ { 0.0f, 0.0f, 0.0f } });
    const auto pulled_gray = pulled.process({ { 0.18f, 0.18f, 0.18f } });

    if (!pulled_black.valid || !pulled_gray.valid || pulled_black.ap0[0] < 0.05f || pulled_black.ap0[0] > 0.07f
        || std::abs(pulled_gray.ap0[0] - 0.18f) > 1e-4f)
        return 1;

    // Reproduce the negative exposure/pull controls shown on the stop ramp.
    settings.exposure_stops = -1.8f;

    FilmPipeline ramp;

    if (!ramp.initialize(settings))
        return 1;

    float previous = -1.0f;

    for (int stop = -8; stop <= 6; ++stop) {
        const float scene = 0.18f * std::exp2(static_cast<float>(stop));
        const auto sample = ramp.process({ { scene, scene, scene } });

        if (!sample.valid || sample.ap0[0] + 1e-6f < previous)
            return 1;

        previous = sample.ap0[0];

        if (stop == -8 && (sample.rec709_gamma24[0] < 0.25f || sample.rec709_gamma24[0] > 0.35f))
            return 1;
    }

    return 0;
}
