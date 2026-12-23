// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file colortransform.h
 * @brief Converts RGB primaries and transfer functions for diagnostics and previews.
 */

#include <array>
#include <string>

/**
 * @class ColorTransform
 * @brief Matrix + transfer-function colour conversion used by diagnostics and simple
 * display previews. This class does NOT implement the ACES RRT or an ACES ODT.
 */
class ColorTransform {
public:
    /**
     * @brief RGB primary sets supported by the matrix conversion.
     */
    enum class ColorSpace { ACES2065_1, AWG3, Rec709 };

    /**
     * @brief Channel encodings supported by the transfer conversion.
     */
    enum class TransferFunction { Linear, LogC3, Gamma24 };

    /**
     * @brief Configures the source and destination encodings and LogC3 exposure index.
     */
    ColorTransform(ColorSpace source_space, TransferFunction source_transfer, ColorSpace destination_space,
                   TransferFunction destination_transfer, int logc3_ei = 800);

    /**
     * @brief Parses a colour-space name. Returns false when the name is unsupported.
     */
    static bool parse_color_space(const std::string& name, ColorSpace& color_space);

    /**
     * @brief Parses a transfer-function name. Returns false when the name is unsupported.
     */
    static bool parse_transfer_function(const std::string& name, TransferFunction& transfer_function);

    /**
     * @brief Returns the canonical name of a supported primary set.
     */
    static const char* color_space_name(ColorSpace color_space);

    /**
     * @brief Returns the canonical name of a supported channel encoding.
     */
    static const char* transfer_function_name(TransferFunction transfer_function);

    /**
     * @brief Reports whether a LogC3 coefficient set exists for the exposure index.
     */
    static bool supported_logc3_ei(int ei);

    /**
     * @brief Decodes input RGB, converts linear primaries with white adaptation, and encodes the result.
     */
    std::array<float, 3> transform(const std::array<float, 3>& rgb) const;

    /**
     * @brief Decodes the configured source transfer function without changing primaries.
     */
    std::array<float, 3> decode_transfer(const std::array<float, 3>& encoded_rgb) const;

    /**
     * @brief Converts linear RGB primaries with Bradford adaptation through D60.
     */
    std::array<float, 3> transform_linear(const std::array<float, 3>& linear_rgb) const;

    /**
     * @brief Encodes linear destination RGB using the configured output transfer function.
     */
    std::array<float, 3> encode_transfer(const std::array<float, 3>& linear_rgb) const;

    /**
     * @brief Returns the configured source primary set.
     */
    ColorSpace source_space() const;

    /**
     * @brief Returns the configured source transfer function.
     */
    TransferFunction source_transfer() const;

    /**
     * @brief Returns the configured destination primary set.
     */
    ColorSpace destination_space() const;

    /**
     * @brief Returns the configured destination transfer function.
     */
    TransferFunction destination_transfer() const;

    /**
     * @brief Returns the exposure index used for LogC3 encoding and decoding.
     */
    int logc3_ei() const;

private:
    ColorSpace source_space_;
    TransferFunction source_transfer_;
    ColorSpace destination_space_;
    TransferFunction destination_transfer_;
    int logc3_ei_;
};
