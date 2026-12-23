// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "adobergbtable.h"
#include "prophotorgbtable.h"
#include <cmath>
#include <iostream>

int
main()
{
    const auto require = [](bool condition) {
        if (!condition)
            throw std::runtime_error("Adobe RGBTable transfer contract failed");
    };
    try {
        require(AdobeRGBTable::encode(0) == 0);
        require(AdobeRGBTable::decode(0) == 0);
        require(std::abs(AdobeRGBTable::encode(AdobeRGBTable::join_linear) - AdobeRGBTable::join_encoded) < 1e-12);
        require(std::abs(AdobeRGBTable::encode(1e-10) / 1e-10 - 32) < 1e-5);
        require(std::abs(AdobeRGBTable::encode(0.18) - std::pow(0.18, 1.0 / 2.2)) < 1e-14);
        double previous = -1;
        for (int i = 0; i <= 10000; ++i) {
            const double linear = double(i) / 10000;
            const double encoded = AdobeRGBTable::encode(linear);
            require(encoded > previous);
            require(std::abs(AdobeRGBTable::decode(encoded) - linear) < 1e-10);
            require(std::abs(AdobeRGBTable::from_ocio(AdobeRGBTable::to_ocio(float(encoded))) - encoded) < 2e-7);
            previous = encoded;
        }
        // The formats intentionally differ in the toe: do not replace this
        // curve with a pure power while preserving only its "2.2" label.
        require(std::abs(AdobeRGBTable::encode(0.0001) - std::pow(0.0001, 1.0 / 2.2)) > 0.01);
        const ProPhotoRGBTable prophoto;
        require(std::abs(ProPhotoRGBTable::encode(ProPhotoRGBTable::join_linear) - ProPhotoRGBTable::join_encoded)
                < 1e-12);
        require(std::abs(ProPhotoRGBTable::encode(1e-10) / 1e-10 - 32) < 1e-4);
        require(std::abs(ProPhotoRGBTable::encode(0.18) - std::pow(0.18, 1.0 / 1.8)) < 1e-14);
        for (int i = 0; i <= 10000; ++i) {
            const double x = double(i) / 10000;
            require(std::abs(ProPhotoRGBTable::decode(ProPhotoRGBTable::encode(x)) - x) < 1e-10);
        }
        const auto white = prophoto.to_ap0({ 1, 1, 1 });
        for (float channel : white)
            require(std::abs(channel - 1) < 1e-6);
        for (int r = 0; r <= 10; ++r)
            for (int g = 0; g <= 10; ++g)
                for (int b = 0; b <= 10; ++b) {
                    const ProPhotoRGBTable::RGB input = { r / 10.f, g / 10.f, b / 10.f };
                    const auto back = prophoto.from_ap0(prophoto.to_ap0(input));
                    for (int c = 0; c < 3; ++c)
                        require(std::abs(input[c] - back[c]) < 3e-6);
                }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
