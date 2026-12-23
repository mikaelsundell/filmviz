// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file reversal_stock_verification.h
 * @brief Checks reversal rendering against packaged curves and explicit references.
 */
#include "colorreversalmodel.h"
#include "compactprofileadapter.h"
#include "filmpipeline.h"
#include "printviewer.h"
#include "runtimeprofiles.h"
#include "test_common.h"
#include <fstream>
#include <nlohmann/json.hpp>
#include <set>

/**
 * @brief Checks packaged reversal curves, positive rendering polarity and the explicit exposure reference.
 *
 * Returns a failing process status when an invariant is broken; an optional output file records
 * diagnostics.
 */
inline int
verify_reversal_stock(const std::string& stock, const std::string& variant, float sigma, int argc, char** argv,
                      double camera_zero = NAN, bool assigned_mtf = false, bool source_defined_basis = false)
{
    const std::string resources = FILMVIZ_TEST_RESOURCE_DIR;
    CompactProfileSelection selection;

    selection.file = resources + "/profiles/native/" + stock + ".fvprofile";
    selection.variant = variant;
    selection.color_reversal = true;
    selection.allow_draft = true;
    selection.source_defined_reversal_dyes = source_defined_basis;

    CompactProfileAdapter::Data data;
    std::string error;
    bool passed = true;

    if (!CompactProfileAdapter::prepare(selection, CompactProfileAdapter::Stage::Negative, 380, 700, 5, data, error))
        return test::finish(false, error);

    passed &= test::check(data.reversal && !data.monochrome, "reversal stock is positive colour reversal");

    if (source_defined_basis) {
        auto unspecified = selection;
        unspecified.source_defined_reversal_dyes = false;
        CompactProfileAdapter::Data rejected;

        passed &= test::check(!CompactProfileAdapter::prepare(unspecified, CompactProfileAdapter::Stage::Negative, 380,
                                                              700, 5, rejected, error),
                              "unspecified source normalization requires an explicit basis policy");
    }

    const auto& c = data.characteristic;

    passed &= test::check(source_defined_basis
                              ? (c.green_density.x.front() > -1.81f && c.green_density.x.front() < -1.77f
                                 && c.green_density.x.back() > .60f && c.green_density.x.back() < .65f)
                              : (c.green_density.x.front() < -2.6f && c.green_density.x.back() > -1),
                          "native absolute log-exposure axis retained; no N mapping invented");

    ColorReversalModel model, native;

    if (!model.initialize(data.reversal_dye, 380, 700, 5) || !native.initialize(data.reversal_dye, 380, 700, 5))
        return test::finish(false, "reversal stock own collectively normalized basis initializes");
    if (!model.prepare_development(c, true) || !native.prepare_development(c, false))
        return test::finish(false, "reversal stock own common-exposure coordinate curves prepare");

    PrintViewer viewer;
    PrintViewer::Settings view;

    view.wavelength_min_nm = model.minimum();
    view.wavelength_max_nm = model.maximum();
    view.wavelength_step_nm = 5;

    if (!viewer.load(resources + "/colorimetry/observers/CIE_xyz_1931_2deg.csv",
                     resources + "/colorimetry/illuminants/CIE_std_illum_D55.csv", view))
        return test::finish(false, "supported-band D55 diagnostic viewer initializes");

    const std::array<SampledCurve, 3> curves = { c.red_density, c.green_density, c.blue_density };
    const float low = std::max({ curves[0].x.front(), curves[1].x.front(), curves[2].x.front() });
    const float high = std::min({ curves[0].x.back(), curves[1].x.back(), curves[2].x.back() });
    std::set<float> points { low, high };
    for (const auto& curve : curves)
        for (float x : curve.x)
            if (x > low && x < high)
                points.insert(x);
    const auto knots = points;
    for (auto a = knots.begin(), b = a; ++b != knots.end(); a = b)
        points.insert((*a + *b) / 2);

    nlohmann::json rows = nlohmann::json::array(), source_bumps = nlohmann::json::array();
    float previous_y = -1;

    FilmDensity previous_target = { INFINITY, INFINITY, INFINITY };

    for (float x : points) {
        const auto amounts = model.develop({ x, x, x }), measured = model.measure(amounts);
        const FilmDensity target = { curves[0].sample(x), curves[1].sample(x), curves[2].sample(x) };
        const std::array<double, 3> residual = { double(measured.red) - target.red,
                                                 double(measured.green) - target.green,
                                                 double(measured.blue) - target.blue };
        auto spectrum = model.synthesize(amounts);
        const auto original = native.synthesize(native.develop({ x, x, x }));

        passed &= test::check(spectrum.x == original.x && spectrum.y == original.y,
                              "reversal stock native/prepared synthesis is exact");

        for (double r : residual)
            passed &= test::near(r, 0, 1e-6, "reversal stock source-derived common-exposure trajectory closes");
        for (auto& d : spectrum.y)
            d = std::pow(10.f, -d);

        const auto viewed = viewer.view(spectrum);
        const auto y = viewed.viewed_xyz.y;
        const bool source_density_rise = target.red > previous_target.red || target.green > previous_target.green
                                         || target.blue > previous_target.blue;

        passed &= test::check(
            std::isfinite(y) && (y >= previous_y || source_density_rise),
            "positive exposure response preserves source shoulder bumps without inventing monotonic source values");

        if (y < previous_y)
            source_bumps.push_back({ { "log10_exposure", x },
                                     { "delta_viewed_y", y - previous_y },
                                     { "source_density_rise", source_density_rise } });

        previous_y = y;
        previous_target = target;
        rows.push_back({ { "log10_exposure", x },
                         { "target", { target.red, target.green, target.blue } },
                         { "amounts", { amounts.red, amounts.green, amounts.blue } },
                         { "residual", residual },
                         { "viewed_ap0", viewed.aces2065_1 },
                         { "viewed_y", y } });
    }

    if (std::isfinite(sigma))
        passed &= test::near(data.grain.sigma[0].y.front(), sigma, 1e-8,
                             "stock scalar is used only under its documented constant-RMS approximation");

    passed &= test::check(data.mtf[0].valid_knots() == assigned_mtf,
                          "MTF availability follows own channel identity evidence");

    StatusADensityCoordinates::Vec3 neutral, flat;
    const auto& reference = data.reversal_dye.visual_neutral_density;

    passed &= test::check(StatusADensityCoordinates::measure_spectrum(reference, reference.x.front(),
                                                                      reference.x.back(), neutral),
                          "native neutral measured independently of the dye inverse");
    passed &= test::check(StatusADensityCoordinates::measure_spectrum({ { 400, 700 }, { 1, 1 } }, 400, 700, flat),
                          "flat spectrum measurement");

    for (double d : flat)
        passed &= test::near(d, 1, 1e-12, "Status-A normalization preserves constant density");

    passed &= test::check(!StatusADensityCoordinates::measure_spectrum(reference, 390, 700, flat),
                          "neutral spectrum is never extended beyond measured support");

    const auto policy = RuntimeProfiles::negative(resources, data.id);
    CompactProfileAdapter::Data normalized;

    if (!CompactProfileAdapter::prepare(policy, CompactProfileAdapter::Stage::Negative, 380, 700, 5, normalized, error))
        return test::finish(false, error);

    passed &= test::check(policy.reversal_source_neutral_reference == !std::isfinite(camera_zero)
                              && !policy.relative_camera_stops,
                          "preview reference is explicit and distinct from a manufacturer N");
    passed &= test::check(normalized.characteristic.green_density.x == c.green_density.x
                              && normalized.characteristic.red_density.x == c.red_density.x,
                          "common source exposure trajectory is unchanged by reference placement");

    const double origin = std::isfinite(camera_zero) ? camera_zero : normalized.reversal_reference_log_exposure;

    if (!std::isfinite(camera_zero))
        passed &= test::near(c.green_density.sample(origin), neutral[1], 1e-6,
                             "own neutral G defines only the relative scene reference");

    FilmPipeline::Settings settings;
    settings.resources_directory = resources;
    settings.negative_profile = data.id;
    settings.print_profile = "none";
    FilmPipeline pipeline;

    if (!pipeline.initialize(settings))
        return test::finish(false, pipeline.error());

    const auto gray = pipeline.process({ .18f, .18f, .18f });

    passed &= test::check(gray.valid && !pipeline.negative_density_calibration(),
                          "reversal stock scene rendering uses positive Status A without negative calibration");
    passed &= test::near(gray.reversal_status_a_density.green, c.green_density.sample(origin), 1e-6,
                         "AP0 0.18 uses this stock's explicit source-reference convention");
    passed &= test::check(pipeline.mtf_available(false) == assigned_mtf
                              && pipeline.grain_available(false) == std::isfinite(sigma),
                          "effects availability respects source evidence and unresolved grain identity");
    passed &= test::check(rows.back()["viewed_y"].get<double>() > rows.front()["viewed_y"].get<double>(),
                          "complete native exposure range has positive reversal polarity");

    if (argc == 2) {
        std::ofstream out(argv[1]);
        out << nlohmann::json(
                   { { "stock", data.id },
                     { "source_digest", data.source_digest },
                     { "growth_knots", model.growth()[0].x.size() },
                     { "viewing_interval_nm", { model.minimum(), model.maximum() } },
                     { "samples", rows },
                     { "source_nonmonotonic_intervals", source_bumps },
                     { "preview_reference_log_exposure", origin },
                     { "reference_green_status_a", neutral[1] },
                     { "scene_exposure_anchor", std::isfinite(camera_zero)
                                                    ? "own camera-stop zero"
                                                    : "own-neutral green renderer convention, not a manufacturer N" } })
                   .dump(2)
            << '\n';
        passed &= bool(out);
    }

    return test::finish(passed,
                        "reversal stock native positive Status-A basis and explicit relative preview reference");
}
