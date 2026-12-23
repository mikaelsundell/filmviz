// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "filmdensitycalibration.h"
#include "filmdyemodel.h"
#include "test_common.h"
#include <limits>

int
main()
{
    bool passed = true;
    FilmSpectralSensitivity sensitivity;

    sensitivity.red_sensitive_log = { { 500, 600, 700 }, { 1, 2, 1 } };
    sensitivity.green_sensitive_log = { { 440, 540, 640 }, { 1, 2, 1 } };
    sensitivity.blue_sensitive_log = { { 380, 450, 520 }, { 1, 2, 1 } };

    FilmCharacteristicCurves curves;

    curves.red_density = { { -4, -1, 0, 1, 4 }, { .2f, .4f, 1.1f, 1.8f, 3.9f } };
    curves.green_density = { { -4, -1, 0, 1, 4 }, { .6f, .8f, 1.5f, 2.2f, 4.3f } };
    curves.blue_density = { { -4, -1, 0, 1, 4 }, { 1, 1.2f, 1.9f, 2.6f, 4.7f } };

    FilmStock stock("synthetic bounded calibration");
    const SampledCurve minimum { { 380, 550, 700 }, { .1f, .2f, .1f } };
    const SampledCurve midscale { { 380, 550, 700 }, { 1.1f, 1.2f, 1.1f } };
    FilmDyeModel model;

    passed &= test::check(stock.initialize(sensitivity, curves)
                              && model.estimate_from_curves(minimum, midscale, stock, 380, 700, 5, 0),
                          "synthetic model initializes");

    if (!passed)
        return 1;

    FilmDensityCalibration::Settings settings;

    settings.iterations = 64;

    const auto zero = model.diagnostics().calibration_record_density;
    const auto floor = model.diagnostics().minimum_record_density;
    FilmDensityCalibration calibration(model, zero, minimum, settings);

    passed &= test::check(calibration.valid(), "bounded calibration initializes");

    const auto anchor = calibration.solve(zero);

    passed &= test::check(anchor.valid && anchor.converged, "native neutral anchor closes");
    // Derivative of the actual spectral/measurement path, independent of the
    // optimizer's derivative implementation.
    StatusMDensitometer meter;
    const float h = .002f;

    for (int j = 0; j < 3; ++j) {
        std::array<float, 3> plus = { zero.red, zero.green, zero.blue }, minus = plus;

        plus[j] += h;
        minus[j] -= h;

        const auto high = meter.measure(model.synthesize_density({ plus[0], plus[1], plus[2] }));
        const auto low = meter.measure(model.synthesize_density({ minus[0], minus[1], minus[2] }));

        for (int c = 0; c < 3; ++c)
            passed &= test::near(calibration.zero_jacobian()[c][j], (high[c] - low[c]) / (2 * h), 1e-4,
                                 "analytic Status-M derivative agrees with independent central difference");
    }

    const FilmDensity known = { 1.3f, 1.6f, 2.1f };
    const auto measured = meter.measure(model.synthesize_density(known));
    const auto base = calibration.zero_measured();
    const FilmDensity target = { float(zero.red + measured[0] - base[0]), float(zero.green + measured[1] - base[1]),
                                 float(zero.blue + measured[2] - base[2]) };

    const auto recovered = calibration.solve(target);

    passed &= test::check(recovered.valid && recovered.converged, "known reachable spectrum closes");
    passed &= test::near(recovered.calibrated_density.red, known.red, 5e-6, "recover reachable red coordinate");
    passed &= test::near(recovered.calibrated_density.green, known.green, 5e-6, "recover reachable green coordinate");
    passed &= test::near(recovered.calibrated_density.blue, known.blue, 5e-6, "recover reachable blue coordinate");

    const FilmDensity unreachable = { 2.2f, .6f, 1 };
    const auto bound = calibration.solve(unreachable);

    passed &= test::check(bound.valid && !bound.converged && bound.stationary,
                          "unreachable target reaches constrained stationarity, not false closure");
    passed &= test::check(bound.calibrated_density.red >= floor.red && bound.calibrated_density.green >= floor.green
                              && bound.calibrated_density.blue >= floor.blue,
                          "no invisible below-floor coordinates escape the solver");
    passed &= test::check(bound.calibrated_density.green == floor.green,
                          "active coordinates are represented canonically at their exact floor");

    const auto objective = [&](FilmDensity coordinate) {
        const auto m = meter.measure(model.synthesize_density(coordinate));
        double error = 0;

        for (int c = 0; c < 3; ++c)
            error += std::pow(m[c] - bound.desired_status_m[c], 2);

        return error;
    };

    const auto value = objective(bound.calibrated_density);

    for (int j = 0; j < 3; ++j)
        for (float direction : { -1.f, 1.f }) {
            std::array<float, 3> candidate = { bound.calibrated_density.red, bound.calibrated_density.green,
                                               bound.calibrated_density.blue };

            candidate[j] += direction * .001f;

            if (candidate[0] < floor.red || candidate[1] < floor.green || candidate[2] < floor.blue)
                continue;

            passed &= test::check(objective({ candidate[0], candidate[1], candidate[2] }) >= value - 1e-8,
                                  "independent feasible neighborhood cannot improve the boundary solution");
        }

    for (float perturbation : { -1e-6f, 0.f, 1e-6f }) {
        const auto close = calibration.solve({ unreachable.red + perturbation, unreachable.green, unreachable.blue });

        passed &= test::check(close.valid && close.stationary, "nearby target has a stationary solution");
        passed &= test::near(close.calibrated_density.red, bound.calibrated_density.red, 5e-6,
                             "small target changes remain small in coordinate space");
        passed &= test::check(close.calibrated_density.green == floor.green,
                              "nearby targets preserve canonical active coordinates");
    }

    settings.jacobian_step = .05;

    FilmDensityCalibration different_step(model, zero, minimum, settings);
    const auto independent = different_step.solve(unreachable);

    passed &= test::check(independent.calibrated_density.red == bound.calibrated_density.red,
                          "bounded solver is independent of finite-difference step size");

    const auto invalid = calibration.solve({ std::numeric_limits<float>::quiet_NaN(), 0, 0 });

    passed &= test::check(!invalid.valid, "reject non-finite target");

    return test::finish(passed, "bounded analytic Status-M calibration");
}
