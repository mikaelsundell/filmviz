// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "colorreversalmodel.h"
#include "filmdirectdata.h"
#include "filmpipeline.h"
#include "runtimeprofiles.h"
#include "test_common.h"
#include <fstream>
#include <nlohmann/json.hpp>
#include <set>

int
main(int argc, char** argv)
{
    bool passed = true;
    const std::string resources = FILMVIZ_TEST_RESOURCE_DIR;
    auto selection = RuntimeProfiles::negative(resources, "ekt100d5285");
    CompactProfileAdapter::Data data;
    std::string error;

    passed &= test::check(selection.color_reversal && selection.relative_camera_stops,
                          "explicit positive relative-stop policy");

    if (!CompactProfileAdapter::prepare(selection, CompactProfileAdapter::Stage::Negative, 380, 700, 5, data, error))
        return test::finish(false, error);

    ColorReversalModel model;

    if (!model.initialize(data.reversal_dye, 380, 700, 5))
        return test::finish(false, "own normalized reversal basis initializes");

    passed &= test::check(model.prepare_development(data.characteristic, true),
                          "own-source common-exposure coordinate curves prepare");
    passed &= test::check(model.minimum() == 405 && model.maximum() == 700,
                          "viewer uses measured support without extended dye tails");

    FilmPipeline::Settings settings;
    settings.resources_directory = resources;
    settings.negative_profile = "ekt100d5285";
    settings.print_profile = "none";
    FilmPipeline pipeline;

    if (!pipeline.initialize(settings))
        return test::finish(false, pipeline.error());

    const auto middle = pipeline.process({ .18f, .18f, .18f }), dark = pipeline.process({ .045f, .045f, .045f }),
               bright = pipeline.process({ .72f, .72f, .72f });

    passed &= test::check(middle.valid && dark.valid && bright.valid, "positive reversal samples render");

    const auto luminance = [](const auto& rgb) { return .34396645 * rgb[0] + .72816610 * rgb[1] - .07213255 * rgb[2]; };

    passed &= test::check(luminance(bright.ap0) > luminance(dark.ap0),
                          "greater scene exposure gives brighter positive output");
    passed &= test::near(middle.reversal_status_a_density.red, data.characteristic.red_density.sample(0), 1e-6,
                         "own N origin, no exposure offset from EI");
    passed &= test::check(!pipeline.negative_density_calibration(), "Status-M negative solve is absent");
    passed &= test::check(middle.negative_status_m_density.red == 0 && middle.print_density.red == 0,
                          "reversal Status-A remains separate from negative/print measurement fields");

    const auto noisy = pipeline.process_density_noise(middle, { .01f, .01f, .01f }, {});

    passed &= test::check(noisy.valid && luminance(noisy.ap0) < luminance(middle.ap0),
                          "positive-film density noise darkens rather than applies a negative inversion");

    auto automatic = settings;
    automatic.print_profile.clear();
    FilmPipeline default_view;

    passed &= test::check(default_view.initialize(automatic) && default_view.settings().print_profile == "none",
                          "reversal defaults to direct viewing when no print is requested");

    FilmDirectData direct;
    passed &= test::check(pipeline.direct_data(direct) && direct.valid() && direct.print_coordinate_count > 0,
                          "positive shared CPU/GPU data exports");

    passed &= test::check(pipeline.grain_available(false) && pipeline.mtf_available(false)
                              && !pipeline.grain_available(true),
                          "own reversal effects available without a print stage");

    FilmPipeline::GrainResponse response;
    passed &= test::check(pipeline.grain_response(middle, false, response),
                          "reversal downstream grain derivative renders");
    FilmPipeline invalid;
    settings.print_profile = "kodak-2383";
    passed &= test::check(!invalid.initialize(settings), "an extra negative-to-print stage is rejected");
    const auto& c = data.characteristic;
    std::array<SampledCurve, 3> curves = { c.red_density, c.green_density, c.blue_density };
    float low = std::max({ curves[0].x.front(), curves[1].x.front(), curves[2].x.front() }),
          high = std::min({ curves[0].x.back(), curves[1].x.back(), curves[2].x.back() });
    std::set<float> points { low, high };
    for (const auto& curve : curves)
        for (float x : curve.x)
            if (x >= low && x <= high)
                points.insert(x);
    const auto native = points;
    for (auto a = native.begin(), b = a; ++b != native.end(); a = b)
        points.insert((*a + *b) / 2);

    nlohmann::json rows = nlohmann::json::array();

    for (float x : points) {
        const FilmDensity target = { curves[0].sample(x), curves[1].sample(x), curves[2].sample(x) };
        const auto amounts = model.develop({ x, x, x });
        const auto measured = model.measure(amounts);
        const auto spectrum = model.synthesize(amounts);
        const std::array<double, 3> residual = { double(measured.red) - target.red,
                                                 double(measured.green) - target.green,
                                                 double(measured.blue) - target.blue };

        passed &= test::check(spectrum.valid_knots(), "positive native spectrum is finite");

        for (double value : residual)
            passed &= test::near(value, 0, 1e-6, "source-derived common-exposure trajectory closes");

        rows.push_back({ { "camera_stops", x / std::log10(2.0) },
                         { "target", { target.red, target.green, target.blue } },
                         { "amounts", { amounts.red, amounts.green, amounts.blue } },
                         { "residual", residual } });
    }
    // A mixed-record state is synthesized from each record's own coordinate
    // curve; no independent total-density triplet is falsely required to close.
    const auto mixed = model.develop({ high, low, 0 });
    const auto actual = model.measure(mixed);

    passed &= test::check(model.synthesize(mixed).valid_knots() && std::isfinite(actual.green),
                          "mixed record exposures remain in the native nonnegative spectral basis");

    auto scaled = data.reversal_dye;
    for (auto& x : scaled.cyan_density.y)
        x *= .5f;
    for (auto& x : scaled.magenta_density.y)
        x *= 2;
    ColorReversalModel other;
    passed &= test::check(other.initialize(scaled, 380, 700, 5), "scaled basis initializes");
    const auto boundary = model.coordinates().solve({ .16996821761131287f, 3.4500088691711426f, .5432182550430298f });

    std::cerr << nlohmann::json({ { "projection_amounts",
                                    { boundary.amounts.red, boundary.amounts.green, boundary.amounts.blue } },
                                  { "residual", boundary.residual },
                                  { "gradient", boundary.projected_gradient },
                                  { "iterations", boundary.iterations },
                                  { "valid", boundary.valid } })
                     .dump()
              << '\n';
    passed &= test::check(boundary.valid && boundary.stationary && !boundary.converged,
                          "extreme colour target reaches a reported stationary boundary, not false closure");
    passed &= test::check(other.prepare_development(data.characteristic, true),
                          "scaled source development coordinates prepare");

    const auto scaled_mixed = other.develop({ high, low, 0 });
    const auto mixed_a = model.synthesize(mixed), mixed_b = other.synthesize(scaled_mixed);

    for (std::size_t i = 0; i < mixed_a.y.size(); ++i)
        passed &= test::near(mixed_a.y[i], mixed_b.y[i], 1e-6,
                             "independent-layer extension is invariant to basis scale");

    const FilmDensity target = { 1, 1, 1 };
    StatusADensityCoordinates::Result a, b;
    const auto first = model.density(target, a), second = other.density(target, b);

    passed &= test::check(a.converged && b.converged, "basis coordinate change closes");

    for (std::size_t i = 0; i < first.y.size(); ++i)
        passed &= test::near(first.y[i], second.y[i], 1e-6, "positive column normalization is not a stock calibration");
    if (argc == 2) {
        std::ofstream output(argv[1]);
        output << nlohmann::json({ { "stock", data.id },
                                   { "source_digest", data.source_digest },
                                   { "growth_knots", model.growth()[0].x.size() },
                                   { "samples", rows } })
                      .dump(2)
               << '\n';
        passed &= bool(output);
    }

    return test::finish(passed, "100D native positive Status-A rendering");
}
