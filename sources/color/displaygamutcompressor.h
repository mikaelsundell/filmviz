// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file displaygamutcompressor.h
 * @brief Compresses linear Rec.709 preview values into the display gamut.
 */

#include <array>

/**
 * @class DisplayGamutCompressor
 * @brief Compresses linear Rec.709 preview values into the display gamut.
 */
class DisplayGamutCompressor {
public:
    /**
     * @brief Compresses linear Rec.709 RGB for preview display while retaining the neutral axis.
     */
    static std::array<float, 3> compress_rec709(const std::array<float, 3>& linear_rgb);
};
