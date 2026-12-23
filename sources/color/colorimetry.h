// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file colorimetry.h
 * @brief Provides XYZ, chromaticity, AP0 and chromatic-adaptation operations.
 */

#include <array>

/**
 * @class Colorimetry
 * @brief Provides XYZ, chromaticity, AP0 and chromatic-adaptation operations.
 */
class Colorimetry {
public:
    /**
     * @brief CIE XYZ tristimulus components; Y carries the caller's luminance scale.
     */
    struct XYZ {
        double x = 0.0;
        double y = 0.0;
        double z = 0.0;
    };

    /**
     * @brief Dimensionless CIE 1931 x/y chromaticity coordinates.
     */
    struct xy {
        double x = 0.0;
        double y = 0.0;
    };

    /**
     * @brief CIELAB L*, a* and b* coordinates relative to an explicit reference white.
     */
    struct Lab {
        double l = 0.0;
        double a = 0.0;
        double b = 0.0;
    };

    /**
     * @brief Row-major 3 by 3 matrix; multiplication treats vectors as columns.
     */
    struct Matrix3 {
        double m[3][3] = { { 0.0, 0.0, 0.0 }, { 0.0, 0.0, 0.0 }, { 0.0, 0.0, 0.0 } };
    };

    /**
     * @brief Converts x/y chromaticity to XYZ with Y = 1.
     *
     * For |y| <= 1e-20, returns (0, 1, 0) to avoid division by zero.
     */
    static XYZ xy_to_xyz_white(double x, double y);

    /**
     * @brief Normalizes XYZ to x/y chromaticity.
     *
     * Returns (0, 0) when |X + Y + Z| <= 1e-20.
     */
    static xy xyz_to_xy(const XYZ& xyz);

    /**
     * @brief Scales all XYZ components to the requested Y, preserving chromaticity.
     *
     * Returns the input unchanged when its |Y| <= 1e-20.
     */
    static XYZ scale_xyz_to_y(const XYZ& xyz, double target_y);

    /**
     * @brief Returns Euclidean distance in the CIE x/y plane, rather than a perceptual colour difference.
     */
    static double chromaticity_distance(const XYZ& a, const XYZ& b);

    /**
     * @brief Multiplies a column of XYZ components by the row-major matrix.
     */
    static XYZ multiply(const Matrix3& matrix, const XYZ& value);

    /**
     * @brief Multiplies a three-component column vector by the row-major matrix.
     */
    static std::array<double, 3> multiply(const Matrix3& matrix, const std::array<double, 3>& value);

    /**
     * @brief Returns a * b; when applied to a vector, b acts first.
     */
    static Matrix3 multiply(const Matrix3& a, const Matrix3& b);

    /**
     * @brief Returns the determinant of the 3 by 3 matrix.
     */
    static double determinant(const Matrix3& matrix);

    /**
     * @brief Computes the inverse of the supplied matrix.
     *
     * @param matrix Matrix to invert.
     * @param result Receives the inverse, or identity when |determinant| <= 1e-20.
     * @return False for the singular-matrix fallback; true when inversion succeeds.
     */
    static bool inverse(const Matrix3& matrix, Matrix3& result);

    /**
     * @brief Returns the 3 by 3 identity matrix.
     */
    static Matrix3 identity();

    /**
     * @brief Builds a Bradford XYZ adaptation matrix between the supplied reference whites.
     *
     * A source LMS component with magnitude <= 1e-20 uses unit gain.
     */
    static Matrix3 bradford_adaptation(const XYZ& source_white, const XYZ& target_white);

    /**
     * @brief Converts XYZ to CIELAB using a white expressed on the same XYZ scale.
     *
     * A near-zero reference-white component uses zero for its normalized XYZ ratio.
     */
    static Lab xyz_to_lab(const XYZ& xyz, const XYZ& white);

    /**
     * @brief Converts CIELAB to XYZ on the scale of the supplied reference white.
     */
    static XYZ lab_to_xyz(const Lab& lab, const XYZ& white);

    /**
     * @brief Returns atan2(b, a) as a hue angle in [0, 360) degrees.
     */
    static double hue_degrees(double a, double b);

    /**
     * @brief Wraps the signed difference from the first hue to the second into [-180, 180] degrees.
     */
    static double signed_hue_delta_degrees(double from_degrees, double to_degrees);

    /**
     * @brief Returns the ACES D60 reference white in XYZ with Y = 1.
     */
    static XYZ aces_d60_white();

    /**
     * @brief Returns ACES D60 chromaticity (0.32168, 0.33767).
     */
    static xy aces_d60_xy();

    /**
     * @brief Converts linear ACES2065-1 RGB to D60-referenced XYZ without a display transform.
     */
    static XYZ ap0_to_xyz_d60(const std::array<double, 3>& ap0);

    /**
     * @brief Converts D60-referenced XYZ to linear ACES2065-1 RGB without clipping.
     */
    static std::array<double, 3> xyz_d60_to_ap0(const XYZ& xyz);
};
