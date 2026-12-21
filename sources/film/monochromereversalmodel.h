// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file monochromereversalmodel.h
 * @brief Converts monochrome reversal density to neutral transmittance.
 */
#include <algorithm>
#include <cmath>
#include <limits>

/**
 * @class MonochromeReversalModel
 * @brief A neutral silver-image viewing approximation from gross diffuse-visual D.
 * This does not establish a scene-exposure anchor or emulate silver toning.
 */
class MonochromeReversalModel {
public:
    /**
     * @brief Converts finite gross density to neutral transmittance; returns NaN for nonfinite input.
     */
    static float transmittance(float gross_density)
    {
        return std::isfinite(gross_density) ? std::pow(10.0f, -std::max(0.0f, gross_density))
                                            : std::numeric_limits<float>::quiet_NaN();
    }
};
