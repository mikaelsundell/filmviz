// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file adobergbtable.h
 * @brief Converts Adobe RGBTable gamma-2.2 coordinates and pure-power OCIO coordinates.
 */
#include <cmath>

/**
 * @class AdobeRGBTable
 * @brief Implements the documented RGBTable gamma-2.2 toe without changing film calibration.
 *
 * The table encoding differs from the bundled OCIO Adobe RGB space near black. Primaries remain Adobe RGB in both representations. Functions
 * accept finite nonnegative values; lookup inputs normally lie in [0,1].
 */
class AdobeRGBTable {
public:
    /** @brief Encodes linear RGB with the RGBTable gamma-2.2 cubic toe and power segment. */
    static double encode(double linear)
    {
        if (linear > join_linear)
            return std::pow(linear, 1.0 / 2.2);

        const double t = linear / join_linear;
        const double t2 = t * t;
        const double t3 = t2 * t;
        return (t3 - 2 * t2 + t) * join_linear * 32.0 + (-2 * t3 + 3 * t2) * join_encoded
               + (t3 - t2) * join_linear * 9.9661890075;
    }

    /** @brief Decodes the monotonic toe by bisection; zero remains exactly zero. */
    static double decode(double encoded)
    {
        if (encoded <= 0)
            return 0;
        if (encoded >= join_encoded)
            return std::pow(encoded, 2.2);

        double low = 0, high = join_linear;
        for (int step = 0; step < 48; ++step) {
            const double mid = (low + high) * 0.5;
            if (encode(mid) < encoded)
                low = mid;
            else
                high = mid;
        }
        return (low + high) * 0.5;
    }

    /** @brief Maps RGBTable encoded coordinates into the bundled OCIO Adobe RGB encoding. */
    static float to_ocio(float encoded) { return float(std::pow(decode(encoded), 1.0 / ocio_exponent)); }

    /** @brief Maps OCIO Adobe RGB encoding to RGBTable encoding; negative values await output clipping. */
    static float from_ocio(float encoded)
    {
        return encoded <= 0 ? encoded : float(encode(std::pow(double(encoded), ocio_exponent)));
    }

    static constexpr double join_linear = 0.0034800731;
    static constexpr double join_encoded = 0.0763027458;
    static constexpr double ocio_exponent = 2.19921875;
};
