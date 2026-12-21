// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "lensmodel.h"

#include <cmath>
#include <iostream>
#include <utility>
#include <vector>

int
main()
{
    constexpr int width = 256, height = 128;
    std::vector<float> source(static_cast<std::size_t>(width) * height * 4u, 0.0f);

    for (int y = 40; y < 70; ++y) {
        for (int x = 40; x < 64; ++x) {
            const std::size_t index = (static_cast<std::size_t>(y) * width + x) * 4u;

            source[index] = source[index + 1] = source[index + 2] = 8.0f;
        }
    }

    const auto at = [](const std::vector<float>& pixels, int x, int y) {
        return pixels[(static_cast<std::size_t>(y) * width + x) * 4u];
    };

    const auto require = [](bool condition, const char* message) {
        if (!condition)
            std::cerr << message << '\n';

        return condition;
    };

    LensModel::Workspace workspace;
    LensModel::Settings settings;

    settings.enabled = true;
    settings.highlight_threshold = 1.0f;
    settings.flare_strength = 1.0f;
    settings.flare_length = 180.0f;

    auto pixels = source;

    LensModel::apply_rgba(pixels.data(), width, height, width * 4 * sizeof(float), settings, workspace);
    // A broad rectangular lamp generates a soft beam over a round halo.
    if (!require(at(pixels, 135, 54) > 0.01f, "flare does not extend from bright source")
        || !require(at(pixels, 135, 62) > 0.001f, "flare lacks a soft beam")
        || !require(at(pixels, 135, 54) > at(pixels, 135, 62), "beam has no bright center")
        || !require(at(pixels, 68, 72) > 0.005f, "flare lacks a surrounding halo")
        || !require(at(pixels, 135, 100) < 0.001f, "flare becomes a broad patch"))
        return 1;

    auto repeated = source;

    LensModel::apply_rgba(repeated.data(), width, height, width * 4 * sizeof(float), settings, workspace);

    if (!require(repeated == pixels, "flare varies between identical frames"))
        return 1;

    // At the finite drawing boundary, the beam must reach zero gradually
    // rather than leave a visible vertical edge against a dark background.
    workspace.sources.clear();

    LensModel::Workspace::FlareSource isolated;

    isolated.x = 100.0f;
    isolated.y = 20.0f;
    isolated.rgb[0] = isolated.rgb[1] = isolated.rgb[2] = 1.0f;
    workspace.sources.push_back(isolated);
    settings.flare_length = 80.0f;
    LensModel::draw_flare(240, 40, settings, workspace);

    if (!require(workspace.flare_horizontal[120] > 0.0f, "flare loses its central beam")
        || !require(workspace.flare_horizontal[129] < 0.05f * workspace.flare_horizontal[120],
                    "flare beam ends abruptly")
        || !require(workspace.flare_horizontal[130] == 0.0f, "flare extends past its support"))
        return 1;

    settings.flare_strength = 0.0f;
    settings.ghost_strength = 1.0f;
    pixels = source;
    LensModel::apply_rgba(pixels.data(), width, height, width * 4 * sizeof(float), settings, workspace);

    if (!require(at(pixels, 203, 72) > 0.001f, "mirrored ghost is missing")
        || !require(at(pixels, 135, 72) < 0.0001f, "ghost becomes a broad patch"))
        return 1;

    std::vector<float> flat(static_cast<std::size_t>(width) * height * 4u, 1.0f);

    settings.ghost_strength = 0.0f;
    settings.vignette_stops = 4.0f;
    LensModel::apply_rgba(flat.data(), width, height, width * 4 * sizeof(float), settings, workspace);

    if (!require(std::abs(at(flat, 0, 0) - 1.0f / 16.0f) < 0.0001f, "four-stop vignette does not reach the corner")
        || !require(at(flat, width / 4, height / 4) < 0.20f, "vignette falloff does not reach into the frame")
        || !require(at(flat, width / 2, height / 2) > 0.999f, "vignette changes the optical center"))
        return 1;
    flat.assign(flat.size(), 1.0f);
    settings.vignette_stops = 10.0f;

    if (!require(LensModel::valid(settings), "ten-stop vignette is rejected"))
        return 1;

    LensModel::apply_rgba(flat.data(), width, height, width * 4 * sizeof(float), settings, workspace);

    if (!require(std::abs(at(flat, 0, 0) - 1.0f / 1024.0f) < 0.0001f, "ten-stop vignette does not reach the corner")
        || !require(at(flat, width / 2, height / 2) > 0.998f, "strong vignette changes the optical center"))
        return 1;

    settings.vignette_stops = 0.0f;
    settings.edge_softness = 8.0f;
    settings.oval = 0.8f;

    std::vector<float> detail(source.size(), 0.0f);

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const std::size_t index = (static_cast<std::size_t>(y) * width + x) * 4u;
            const float checker = (x + y) % 2 == 0 ? 1.0f : 0.0f;

            detail[index] = detail[index + 1] = detail[index + 2] = checker;
            detail[index + 3] = 1.0f;
        }
    }

    LensModel::apply_rgba(detail.data(), width, height, width * 4 * sizeof(float), settings, workspace);

    if (!require(at(detail, width / 2, height / 2) > 0.95f, "focus falloff softens the optical center")
        || !require(at(detail, 8, 8) < 0.75f, "focus falloff retains too much corner detail"))
        return 1;

    // A peripheral point should acquire a clearly tangential PSF at maximum
    // swirl. Rotating a nearly round kernel would leave these moments alike.
    constexpr int spot_x = 220, spot_y = 64;

    settings.oval = 0.0f;

    const auto spot_spread = [&](float swirl) {
        settings.swirl = swirl;

        std::vector<float> spot(source.size(), 0.0f);
        const std::size_t center = (static_cast<std::size_t>(spot_y) * width + spot_x) * 4u;

        spot[center] = spot[center + 1] = spot[center + 2] = 1.0f;
        LensModel::apply_rgba(spot.data(), width, height, width * 4 * sizeof(float), settings, workspace);

        float horizontal = 0.0f, vertical = 0.0f;

        for (int y = spot_y - 16; y <= spot_y + 16; ++y) {
            for (int x = spot_x - 16; x <= spot_x + 16; ++x) {
                const float value = at(spot, x, y);

                horizontal += value * (x - spot_x) * (x - spot_x);
                vertical += value * (y - spot_y) * (y - spot_y);
            }
        }

        return std::pair<float, float> { horizontal, vertical };
    };

    const auto radial = spot_spread(0.0f);
    const auto swirled = spot_spread(1.0f);

    if (!require(radial.first > radial.second, "neutral falloff is not radial")
        || !require(swirled.second > 1.8f * swirled.first,
                    "maximum swirl does not produce a visible mid-field tangential PSF"))
        return 1;

    settings.enabled = false;
    pixels = source;
    LensModel::apply_rgba(pixels.data(), width, height, width * 4 * sizeof(float), settings, workspace);

    if (!require(pixels == source, "disabled lens changes the source"))
        return 1;
}
