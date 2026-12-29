// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

#include <array>
#include <string>
#include <vector>

struct ApdSample {
    double wavelength;
    std::array<double, 3> response;
};

// Read the SMPTE ST 2065-2 table and normalize each channel to unit
// integrated response for a perfectly transmitting sample.
std::vector<ApdSample> load_apd_responsivities(const std::string& resources);
