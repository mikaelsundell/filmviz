// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "preparedprofile.h"
#include "statusmdensitometer.h"
#include "test_common.h"
#include <limits>

int
main()
{
    bool passed = true;
    const SampledCurve curve { { -7.3f, -7.299f, -2, .00001f, .00002f, 3, 19.1f },
                               { .125f, 9, -3, 1e-5f, 1e4f, .333333f, 2 } };

    PreparedCurveLookup table;

    passed &= test::check(table.build(curve, 64), "prepare uneven curve");

    const auto compare = [&](float x) {
        const float expected = curve.sample(std::clamp(x, curve.x.front(), curve.x.back()));

        return table.sample_clamped(x) == expected;
    };

    bool identical = true;

    for (int i = 0; i < 100001; ++i)
        identical &= compare(-10.0f + 35.0f * i / 100000.0f);

    for (float x : curve.x) {
        identical &= compare(x);
        identical &= compare(std::nextafter(x, -std::numeric_limits<float>::infinity()));
        identical &= compare(std::nextafter(x, std::numeric_limits<float>::infinity()));
    }

    passed &= test::check(
        identical,
        "indexed characteristic lookup preserves native float arithmetic at knots, interiors and boundaries");
    passed &= test::check(!table.build({ { 1, 1 }, { 2, 3 } }), "reject duplicate knots");

    const auto row = [](float x) {
        return PreparedExposureTable::Row { .3f + x / 1000, .1f + x / 100, .8f + x / 300, .03f + x / 200 };
    };

    SampledCurve full;

    for (float x = 380; x <= 700; x += 5) {
        full.x.push_back(x);
        full.y.push_back(std::sin(x) * .7f + .2f);
    }

    SampledCurve subset = full;

    subset.x.erase(subset.x.begin(), subset.x.begin() + 4);
    subset.y.erase(subset.y.begin(), subset.y.begin() + 4);
    subset.x.resize(45);
    subset.y.resize(45);

    const SampledCurve irregular { { 380, 401.3f, 560.2f, 699 }, { .13f, -.7f, .111111f, .9f } };

    for (bool print : { false, true }) {
        PreparedExposureTable exposure;

        passed &= test::check(exposure.build(380, 700, 5, row, print), "prepare spectral exposure");

        bool equal = true;

        for (const auto& spectrum : { full, subset, irregular }) {
            FilmExposure native;

            for (float x = 380; x <= 700; x += 5) {
                const auto weights = row(x);
                const float sample = spectrum.sample(x);
                const float power = print ? weights[0] * std::max(0.0f, sample) : sample;

                native.red += power * weights[1] * 5;
                native.green += power * weights[2] * 5;
                native.blue += power * weights[3] * 5;
            }

            const auto cached = exposure.expose(spectrum);

            equal &= native.red == cached.red && native.green == cached.green && native.blue == cached.blue;
        }

        passed &= test::check(equal, "prepared exposure equals native for full, subset and irregular spectra");
    }

    StatusMDensitometer native, cached;

    cached.prepare_grid(full.x);
    passed &= test::check(native.measure(full) == cached.measure(full), "cached Status-M weights preserve result");
    passed &= test::check(native.measure(irregular) == cached.measure(irregular), "Status-M arbitrary-grid fallback");
    full.y[10] = std::numeric_limits<float>::quiet_NaN();
    passed &= test::check(native.measure(full) == cached.measure(full),
                          "cached Status-M preserves invalid-sample policy");

    return test::finish(passed, "prepared native profile tables");
}
