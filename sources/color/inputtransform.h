// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file inputtransform.h
 * @brief Converts encoded input RGB to scene-linear ACES2065-1 through OCIO.
 */

#include <array>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

/**
 * @class InputTransform
 * @brief OCIO input colour spaces -> scene-linear ACES2065-1 (AP0/D60).
 */
class InputTransform {
public:
    /**
     * @brief The first two catalog indices retain compatibility with existing callers.
     */
    enum class Encoding : int { AWG3_LogC3_EI800 = 0, ACES2065_1_Linear = 1 };

    /**
     * @brief Builds the OCIO processor for the selected input encoding.
     */
    explicit InputTransform(Encoding encoding = Encoding::AWG3_LogC3_EI800, const std::string& resources = "");

    /**
     * @brief Transforms one encoded input pixel to scene-linear AP0/D60.
     */
    std::array<float, 3> to_ap0(const std::array<float, 3>& rgb) const;

    /**
     * @brief Transforms RGB in a strided RGBA image in place; alpha is retained.
     */
    void apply_rgba(float* pixels, int width, int height, std::ptrdiff_t row_bytes) const;

    /**
     * @brief Returns the selected input encoding.
     */
    Encoding encoding() const;

    /**
     * @brief Returns the colour spaces available in the selected OCIO resource configuration.
     */
    static const std::vector<std::string>& profiles(const std::string& resources = "");

    /**
     * @brief Resolves a configured colour-space name to an input encoding.
     */
    static bool parse_encoding(const std::string& name, Encoding& encoding, const std::string& resources = "");

    /**
     * @brief Returns the display name for an input encoding.
     */
    static const char* name(Encoding encoding);

private:
    struct Impl;
    std::shared_ptr<const Impl> impl_;
    Encoding encoding_;
};
