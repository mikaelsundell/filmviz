// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "prophotorgbtable.h"
#include <cmath>
#include <stdexcept>

ProPhotoRGBTable::ProPhotoRGBTable()
{
    const auto d50 = Colorimetry::xy_to_xyz_white(0.3457, 0.3585);
    Colorimetry::Matrix3 prophoto_xyz
        = { { { 0.7977, 0.1352, 0.0313 }, { 0.2880, 0.7119, 0.0001 }, { 0.0000, 0.0000, 0.8249 } } };
    const double white[3] = { d50.x, d50.y, d50.z };
    for (int row = 0; row < 3; ++row) {
        const double sum = prophoto_xyz.m[row][0] + prophoto_xyz.m[row][1] + prophoto_xyz.m[row][2];
        for (double& value : prophoto_xyz.m[row])
            value *= white[row] / sum;
    }
    Colorimetry::Matrix3 inverse;
    if (!Colorimetry::inverse(prophoto_xyz, inverse))
        throw std::runtime_error("Singular ProPhoto matrix");
    Colorimetry::Matrix3 ap0_xyz;
    for (int column = 0; column < 3; ++column) {
        std::array<double, 3> primary = { 0, 0, 0 };
        primary[column] = 1;
        const auto xyz = Colorimetry::ap0_to_xyz_d60(primary);
        ap0_xyz.m[0][column] = xyz.x;
        ap0_xyz.m[1][column] = xyz.y;
        ap0_xyz.m[2][column] = xyz.z;
    }
    ap0_to_linear_ = Colorimetry::multiply(
        inverse, Colorimetry::multiply(Colorimetry::bradford_adaptation(Colorimetry::aces_d60_white(), d50), ap0_xyz));
    if (!Colorimetry::inverse(ap0_to_linear_, linear_to_ap0_))
        throw std::runtime_error("Singular ProPhoto/AP0 matrix");
}

double
ProPhotoRGBTable::encode(double linear)
{
    if (linear <= 0)
        return linear * 32;
    if (linear > join_linear)
        return std::pow(linear, 1.0 / 1.8);
    const double t = linear / join_linear, t2 = t * t, t3 = t2 * t;
    return (t3 - 2 * t2 + t) * join_linear * 32 + (-2 * t3 + 3 * t2) * join_encoded
           + (t3 - t2) * join_linear * 13.064306598;
}

double
ProPhotoRGBTable::decode(double encoded)
{
    if (encoded <= 0)
        return 0;
    if (encoded >= join_encoded)
        return std::pow(encoded, 1.8);
    double low = 0, high = join_linear;
    for (int step = 0; step < 48; ++step) {
        const double middle = (low + high) * 0.5;
        if (encode(middle) < encoded)
            low = middle;
        else
            high = middle;
    }
    return (low + high) * 0.5;
}

ProPhotoRGBTable::RGB
ProPhotoRGBTable::to_ap0(const RGB& encoded) const
{
    const std::array<double, 3> linear = { decode(encoded[0]), decode(encoded[1]), decode(encoded[2]) };
    const auto value = Colorimetry::multiply(linear_to_ap0_, linear);
    return { float(value[0]), float(value[1]), float(value[2]) };
}

ProPhotoRGBTable::RGB
ProPhotoRGBTable::from_ap0(const RGB& ap0) const
{
    const std::array<double, 3> value = { ap0[0], ap0[1], ap0[2] };
    const auto linear = Colorimetry::multiply(ap0_to_linear_, value);
    return { float(encode(linear[0])), float(encode(linear[1])), float(encode(linear[2])) };
}
