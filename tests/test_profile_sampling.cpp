// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "filmdyemodel.h"
#include "test_common.h"

FilmStock
synthetic_stock(bool refined)
{
    FilmSpectralSensitivity sensitivity;

    sensitivity.blue_sensitive_log = { { 380, 450, 520 }, { 1, 2, 1 } };
    sensitivity.green_sensitive_log = { { 440, 540, 640 }, { 1, 2, 1 } };
    sensitivity.red_sensitive_log = { { 500, 600, 700 }, { 1, 2, 1 } };

    if (refined) {
        const auto original = sensitivity.red_sensitive_log;
        SampledCurve curve;

        for (int wavelength = 500; wavelength < 600; ++wavelength) {
            curve.x.push_back(static_cast<float>(wavelength));
            curve.y.push_back(original.sample(static_cast<float>(wavelength)));
        }

        curve.x.insert(curve.x.end(), { 600, 700 });
        curve.y.insert(curve.y.end(), { 2, 1 });
        sensitivity.red_sensitive_log = curve;
    }

    FilmCharacteristicCurves characteristic;

    characteristic.red_density = { { -4, -1, 0, 1, 4 }, { .1f, .3f, 1, 1.7f, 3.8f } };
    characteristic.green_density = characteristic.blue_density = characteristic.red_density;

    FilmStock stock("synthetic sampling invariant, not film measurements");

    if (!stock.initialize(sensitivity, characteristic))
        std::abort();

    return stock;
}

int
main()
{
    const auto coarse = synthetic_stock(false), refined = synthetic_stock(true);
    const SampledCurve minimum { { 400.125f, 550.125f, 700.125f }, { .1f, .1f, .1f } };
    const SampledCurve midscale { { 400.125f, 550.125f, 700.125f }, { 1.1f, 1.1f, 1.1f } };
    FilmDyeModel a, b;
    bool passed = test::check(a.estimate_from_curves(minimum, midscale, coarse, 380, 700, 5, 0),
                              "coarse model initializes");
    passed &= test::check(b.estimate_from_curves(minimum, midscale, refined, 380, 700, 5, 0),
                          "refined model initializes");

    if (!passed)
        return 1;

    passed &= test::check(a.neutral_increment().x.front() == 405 && a.neutral_increment().x.back() == 700,
                          "basis uses supported points on the requested lattice, including 700 nm");
    passed &= test::near(a.neutral_increment().sample(700), 1.0, 1e-6,
                         "supported spectral increment is not lost at upper grid edge");
    passed &= test::near(a.diagnostics().cyan_prior_center_nm, b.diagnostics().cyan_prior_center_nm, 1e-5,
                         "inserting collinear log-sensitivity knots cannot move the prior center");
    passed &= test::near(a.diagnostics().cyan_prior_sigma_nm, b.diagnostics().cyan_prior_sigma_nm, 1e-5,
                         "inserting collinear knots cannot change prior width");

    return test::finish(passed, "profile sampling representation invariance");
}
