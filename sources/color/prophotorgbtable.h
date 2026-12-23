// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file prophotorgbtable.h
 * @brief Provides diagnostic ProPhoto/D50 RGBTable coordinates and Adobe's gamma-1.8 toe.
 */
#include "colorimetry.h"
#include <array>

/**
 * @class ProPhotoRGBTable
 * @brief Converts Adobe ProPhoto RGBTable samples to/from linear ACES2065-1.
 *
 * Uses the published DNG SDK ProPhoto matrix, normalized to D50, Bradford
 * adaptation to ACES D60, and the RGBTable gamma-1.8 cubic toe. This is not
 * the standard ICC ROMM transfer curve. No stock calibration is performed.
 */
class ProPhotoRGBTable {
public:
    using RGB = std::array<float, 3>;

    /** @brief Builds invertible D50/D60 colour-coordinate matrices; throws if singular. */
    ProPhotoRGBTable();

    /** @brief Decodes unit-domain RGBTable coordinates to unclipped linear AP0. */
    RGB to_ap0(const RGB& encoded) const;

    /**
     * @brief Encodes AP0 to RGBTable coordinates without upper clipping.
     *
     * Negative linear components retain a negative sign using the zero slope,
     * so diagnostics can count out-of-gamut inputs before the lookup clamps.
     */
    RGB from_ap0(const RGB& ap0) const;

    /** @brief Encodes nonnegative linear values with the documented gamma-1.8 toe. */
    static double encode(double linear);

    /** @brief Decodes nonnegative encoded values; values <= 0 return zero. */
    static double decode(double encoded);

    static constexpr double join_linear = 8.2118790552e-4;
    static constexpr double join_encoded = 0.019310851;

private:
    Colorimetry::Matrix3 ap0_to_linear_, linear_to_ap0_;
};
