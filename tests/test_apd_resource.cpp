// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "test_common.h"
#include "apdresponsivity.h"

#include <array>

int
main()
{
    bool passed = true;

    const auto samples = load_apd_responsivities(FILMVIZ_TEST_RESOURCE_DIR);
    passed &= test::check(samples.size() == 186, "ACES APD resource contains the 186 SMPTE samples");
    passed &= test::near(samples.front().wavelength, 360.0, 0.0, "ACES APD first wavelength");
    passed &= test::near(samples.back().wavelength, 730.0, 0.0, "ACES APD last wavelength");

    std::array<double, 3> peak = {};
    std::array<double, 3> peak_wavelength = {};
    for (const auto& sample : samples)
        for (std::size_t channel = 0; channel < peak.size(); ++channel)
            if (sample.response[channel] > peak[channel]) {
                peak[channel] = sample.response[channel];
                peak_wavelength[channel] = sample.wavelength;
            }

    const std::array<double, 3> expected_peak_wavelength = { { 692.0, 550.0, 466.0 } };

    const std::array<double, 3> expected_peak = { { 0.0212974400477063, 0.0478918028390261, 0.0348621550389759 } };

    for (int channel = 0; channel < 3; ++channel) {
        passed &= test::near(peak_wavelength[channel], expected_peak_wavelength[channel], 0.0,
                             "ACES APD channel peak wavelength");

        passed &= test::near(peak[channel], expected_peak[channel], 1e-15, "ACES APD calibrated peak amplitude");
    }

    return test::finish(passed, "ACES APD resource integrity");
}
