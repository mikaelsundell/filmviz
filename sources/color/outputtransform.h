// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file outputtransform.h
 * @brief Converts viewed AP0 RGB to the selected output encoding through OCIO.
 */
#include <array>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

/**
 * @class OutputTransform
 * @brief Viewed AP0 -> selected output colour space. No display/view transform is added.
 */
class OutputTransform {
public:
    /**
     * @brief Preserve the original output indices for saved settings and C++ callers.
     */
    enum class Encoding : int { AP0Linear = 0, Rec709Gamma24 = 1 };

    /**
     * @brief Builds the OCIO processor for the selected output encoding.
     */
    explicit OutputTransform(Encoding encoding = Encoding::AP0Linear, const std::string& resources = "");

    /**
     * @brief Transforms one viewed AP0 pixel into the selected output encoding.
     */
    std::array<float, 3> from_ap0(const std::array<float, 3>& rgb) const;

    /**
     * @brief Converts RGB channels of a strided image in place.
     */
    void apply(float* pixels, int width, int height, int channels, std::ptrdiff_t row_bytes) const;

    /**
     * @brief Returns output colour spaces available in the selected OCIO configuration.
     */
    static const std::vector<std::string>& profiles(const std::string& resources = "");

    /**
     * @brief Resolves a configured colour-space name to an output encoding.
     */
    static bool parse_encoding(const std::string& name, Encoding& encoding, const std::string& resources = "");

    /** @brief Returns the developed-negative ADX bit depth, or zero for other encodings. */
    static int negative_adx_bits(Encoding encoding, const std::string& resources);

    int negative_adx_bits() const;

private:
    struct Impl;
    std::shared_ptr<const Impl> impl_;
    Encoding encoding_;
};
