// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file rgb2spec_reference.h
 * @brief Independently evaluates FP32 reconstruction packets with double accumulation.
 */

#include "mitsuba/rgb2spec.h"
#include <array>
#include <cmath>
#include <stdexcept>

namespace Rgb2SpecReference {
using RGB = std::array<double, 3>;

// Independently integrate the published FP32 packet with double accumulation
// and evaluate Lab in double. No LM internals or old rendered values are used.
static RGB
lab(const RGB2Spec& model, const RGB& rgb)
{
    const float* matrix = model.fwd + 4 * model.nfine;
    RGB f;
    const double d = 6.0 / 29.0;

    for (int k = 0; k < 3; ++k) {
        double value = 0;

        for (int c = 0; c < 3; ++c)
            value += matrix[k * 3 + c] * rgb[c];

        value /= matrix[9 + k];
        f[k] = value > d * d * d ? std::cbrt(value) : value / (3 * d * d) + 4.0 / 29.0;
    }

    return { 116 * f[1] - 16, 500 * (f[0] - f[1]), 200 * (f[1] - f[2]) };
}

static double
cost(const RGB2Spec& model, float* packet, const RGB& target)
{
    RGB rgb = {};

    for (unsigned i = 0; i < model.nfine; ++i) {
        const float nm = 360.0f + 470.0f * model.fwd[i];
        const double value = rgb2spec_eval_precise(packet, nm);

        if (!std::isfinite(value) || value < 0 || value > 1)
            throw std::runtime_error("Invalid published spectrum");
        for (int c = 0; c < 3; ++c)
            rgb[c] += value * model.fwd[(c + 1) * model.nfine + i];
    }

    const auto actual = lab(model, rgb), wanted = lab(model, target);
    double error = 0;

    for (int c = 0; c < 3; ++c)
        error += (actual[c] - wanted[c]) * (actual[c] - wanted[c]);

    return error;
}

}  // namespace Rgb2SpecReference
