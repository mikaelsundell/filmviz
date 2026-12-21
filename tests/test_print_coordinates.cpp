// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "filmpipeline.h"
#include "printdensitycoordinates.h"
#include "printdyemodel.h"
#include "runtimeprofiles.h"
#include "test_common.h"
#include <fstream>
#include <nlohmann/json.hpp>
#include <set>

int
main(int argc, char** argv)
{
    bool passed = true;
    nlohmann::json reports = nlohmann::json::array();

    for (const char* stock : { "kodak-2393", "exrprint5386" }) {
        CompactProfileAdapter::Data data;
        std::string error;
        auto selection = RuntimeProfiles::print(FILMVIZ_TEST_RESOURCE_DIR, stock);

        passed &= test::check(selection.print_status_a_coordinates, "explicit native Status-A policy");
        passed &= test::check(CompactProfileAdapter::prepare(selection, CompactProfileAdapter::Stage::Print, 380, 700,
                                                             5, data, error),
                              error);

        FilmPipeline::Settings settings;
        settings.resources_directory = FILMVIZ_TEST_RESOURCE_DIR;
        settings.print_profile = stock;
        FilmPipeline pipeline;

        passed &= test::check(pipeline.initialize(settings), "native print pipeline initializes");

        auto rejected_settings = settings;
        rejected_settings.print_cyan_amplitude = 1;
        FilmPipeline rejected_pipeline;

        passed &= test::check(!rejected_pipeline.initialize(rejected_settings),
                              "public settings cannot override native coordinates with legacy calibration");

        FilmPipeline restarted;

        passed &= test::check(restarted.initialize(pipeline.settings()),
                              "native settings can be reused without hidden amplitude calibration");

        const auto gray = pipeline.process({ .18f, .18f, .18f });

        passed &= test::check(gray.valid && gray.print_coordinate_solve, "new print coordinate path is active");
        passed &= test::near(gray.print_density.red, data.print_lad[0], 1e-5, "own red LAD timing reference");
        passed &= test::near(gray.print_density.green, data.print_lad[1], 1e-5, "own green LAD timing reference");
        passed &= test::near(gray.print_density.blue, data.print_lad[2], 1e-5, "own blue LAD timing reference");

        auto conflicting = selection;
        conflicting.print_density_amplitudes = { 1, 1, 1 };
        CompactProfileAdapter::Data rejected;

        passed &= test::check(!CompactProfileAdapter::prepare(conflicting, CompactProfileAdapter::Stage::Print, 380,
                                                              700, 5, rejected, error),
                              "legacy amplitudes cannot leak into native coordinates");

        PrintFilmStock native_stock(stock);
        PrintDyeModel legacy;

        passed &= test::check(native_stock.load_profile(FILMVIZ_TEST_RESOURCE_DIR, stock)
                                  && native_stock.uses_native_status_a_coordinates(),
                              "catalogue stock retains its own coordinate policy");
        passed &= test::check(!legacy.build(native_stock),
                              "legacy 2383 diagnostic cannot borrow calibration for this stock");

        PrintDensityCoordinates model;

        if (!model.initialize(data.print_dye))
            return test::finish(false, "native print basis initialization");
        for (const PrintDensityCoordinates::Vec3& known : { PrintDensityCoordinates::Vec3 { 0, 0, 0 },
                                                            { 1, 1, 1 },
                                                            { 4, 3, 2 },
                                                            { 0, 1.4, .4 },
                                                            { 2, 0, .2 },
                                                            { 0, 0, 3 } }) {
            PrintDensityCoordinates::Vec3 target;
            PrintDensityCoordinates::Mat3 jacobian;

            passed &= test::check(model.evaluate(known, target, jacobian), "known-state forward measurement");

            const auto solved = model.solve({ float(target[0]), float(target[1]), float(target[2]) });

            passed &= test::check(solved.valid && solved.converged, "recover known nonnegative print state");
            passed &= test::near(solved.amounts.red, known[0], 2e-5, "cyan coordinate recovery");
            passed &= test::near(solved.amounts.green, known[1], 2e-5, "magenta coordinate recovery");
            passed &= test::near(solved.amounts.blue, known[2], 2e-5, "yellow coordinate recovery");
        }

        const auto& curves = data.characteristic;
        const std::array<SampledCurve, 3> c = { curves.red_density, curves.green_density, curves.blue_density };
        float low = std::max({ c[0].x.front(), c[1].x.front(), c[2].x.front() }),
              high = std::min({ c[0].x.back(), c[1].x.back(), c[2].x.back() });
        std::set<float> points { low, high };

        for (const auto& curve : c)
            for (float x : curve.x)
                if (x >= low && x <= high)
                    points.insert(x);

        const auto native = points;

        for (auto i = native.begin(), next = i; ++next != native.end(); i = next)
            points.insert((*i + *next) / 2);

        nlohmann::json rows = nlohmann::json::array();

        for (float exposure : points) {
            FilmDensity target = { c[0].sample(exposure), c[1].sample(exposure), c[2].sample(exposure) };
            const auto solve = model.solve(target);

            passed &= test::check(solve.valid && solve.converged, "native common-exposure Status-A closure");
            rows.push_back({ { "log_exposure", exposure },
                             { "target", { target.red, target.green, target.blue } },
                             { "amounts", { solve.amounts.red, solve.amounts.green, solve.amounts.blue } },
                             { "residual", solve.residual },
                             { "valid", solve.valid },
                             { "converged", solve.converged } });
        }

        if (std::string(stock) == "exrprint5386") {
            passed &= test::check(data.sensitivity.red_sensitive_log.intervals.size() == 2,
                                  "measured red sensitivity branches preserved");
            passed &= test::check(std::isnan(data.sensitivity.red_sensitive_log.sample(500, NAN)),
                                  "no interpolation across clipped sensitivity gap");
        }

        const auto unreachable = model.solve({ 0, 5, 0 });

        passed &= test::check(unreachable.valid && unreachable.stationary && !unreachable.converged,
                              "unreachable chromatic target is a reported bounded projection, not false closure");
        passed &= test::check(model.packed().size() == 12 + 8 * model.sample_count(),
                              "shared CPU/GPU quadrature layout");
        reports.push_back({ { "stock", stock },
                            { "source_digest", data.source_digest },
                            { "quadrature_count", model.sample_count() },
                            { "interval_nm", { model.minimum_wavelength(), model.maximum_wavelength() } },
                            { "samples", rows } });
    }

    if (argc == 2) {
        std::ofstream output(argv[1]);
        output << reports.dump(2) << '\n';
        passed &= bool(output);
    }

    return test::finish(passed, "native Status-A print coordinate conversion");
}
