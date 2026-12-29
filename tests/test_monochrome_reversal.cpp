// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "compactfilmprofile.h"
#include "filmpipeline.h"
#include "monochromereversalmodel.h"
#include "profileinventory.h"
#include "test_common.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <nlohmann/json.hpp>

int
main(int argc, char** argv)
{
    bool passed = true;
    FilmPipeline::Settings settings;

    settings.resources_directory = FILMVIZ_TEST_RESOURCE_DIR;
    settings.print_profile = "none";
    settings.compact_negative.file = std::string(FILMVIZ_TEST_RESOURCE_DIR) + "/profiles/native/trix7266.fvprofile";
    settings.compact_negative.variant = "standard";
    settings.compact_negative.allow_draft = true;
    settings.compact_negative.monochrome_reversal = true;
    // Profiles publish the characteristic with middle grey at x = 0, so scene
    // exposure reads the native curve directly at x = log10(E / E_grey).

    FilmPipeline pipeline;

    passed &= test::check(pipeline.initialize(settings), "explicit monochrome reversal: " + pipeline.error());

    if (!passed)
        return 1;

    passed &= test::check(pipeline.negative_density_calibration() == nullptr,
                          "visual silver density never enters Status-M colour solve");

    const auto reference = pipeline.process({ .18f, .18f, .18f });
    CompactFilmProfile asset;

    passed &= test::check(asset.load(settings.compact_negative.file), "native reversal loads");

    const auto found = std::find_if(asset.series().begin(), asset.series().end(),
                                    [](const auto& s) { return s.kind == "characteristic"; });

    if (found == asset.series().end())
        return 1;

    float previous = -1;

    passed &= test::near(pipeline.settings().negative_zero_stop_log_exposure, 0.0f, 0.0f,
                         "middle grey is the published x = 0");

    for (int step = 1; step <= 6; ++step) {
        // Six exposures spread through the published curve.
        const float x = found->x.front() + (found->x.back() - found->x.front()) * step / 7.0f;
        const float factor = std::pow(10.0f, x);
        FilmExposure exposure { reference.negative_exposure.red * factor, reference.negative_exposure.green * factor,
                                reference.negative_exposure.blue * factor };
        const auto result = pipeline.process_negative_exposure(exposure);
        float native = 0;

        passed &= test::check(found->sample(x, native) && result.valid, "native reversal exposure probe valid");
        passed &= test::near(result.negative_status_m_density.red, native, 2e-6,
                             "gross visual density equals native curve without inversion/fitting");
        passed &= test::near(result.ap0[0], std::pow(10.0f, -native), 2e-6,
                             "positive view is transmittance, not negative inversion or gray normalization");
        passed &= test::check(result.ap0[0] >= previous, "reversal brightens with increasing exposure");
        previous = result.ap0[0];

        const auto noisy = pipeline.process_density_noise(result, { .01f, .01f, .01f }, {});

        passed &= test::check(noisy.valid && noisy.ap0[0] < result.ap0[0], "positive density noise darkens reversal");
    }

    nlohmann::json verified = nlohmann::json::array();

    std::vector<std::string> stocks;

    for (const auto& item : ProfileInventory::catalog(FILMVIZ_TEST_RESOURCE_DIR))
        if (item.function == "reversal" && item.image_type == "monochrome")
            for (const auto& variant : item.variants)
                if (variant.renderable)
                    stocks.push_back(variant.identifier);

    passed &= test::check(stocks.size() >= 3, "every monochrome reversal stock is checked");

    for (const auto& stock : stocks) {
        const auto policy = ProfileInventory::selection(FILMVIZ_TEST_RESOURCE_DIR, stock, false);
        CompactProfileAdapter::Data data;
        std::string error;

        if (!CompactProfileAdapter::prepare(policy, CompactProfileAdapter::Stage::Negative, 380, 700, 5, data, error))
            return test::finish(false, error);

        passed &= test::near(data.middle_grey_log_exposure, data.monochrome_reference_log_exposure, 0,
                             "middle grey at the density 1.0 crossing");

        const auto& curve = data.characteristic.red_density;

        passed &= test::near(curve.sample(data.monochrome_reference_log_exposure), 1, 2e-6,
                             "own native density crossing");

        CompactFilmProfile source;

        passed &= test::check(source.load(policy.file), "native monochrome stock loads");

        const auto native = std::find_if(source.series().begin(), source.series().end(), [&](const auto& s) {
            return s.kind == "characteristic" && s.variant_id == policy.variant;
        });

        if (native == source.series().end())
            return 1;

        passed &= test::check(curve.x.size() == native->x.size(), "all native curve knots preserved");

        for (std::size_t k = 0; k < curve.x.size(); ++k) {
            passed &= test::near(curve.x[k], native->x[k], 2e-7, "native log exposure unchanged");
            passed &= test::near(curve.y[k], native->y[k], 2e-7, "native visual density unchanged");
        }

        FilmPipeline::Settings render;
        render.resources_directory = FILMVIZ_TEST_RESOURCE_DIR;
        render.negative_profile = stock;
        render.print_profile = "none";
        FilmPipeline auto_pipeline;

        if (!auto_pipeline.initialize(render))
            return test::finish(false, auto_pipeline.error());

        const auto gray = auto_pipeline.process({ .18f, .18f, .18f });

        passed &= test::check(gray.valid && !auto_pipeline.negative_density_calibration(),
                              "positive monochrome camera uses no negative colour calibration");
        passed &= test::near(gray.negative_status_m_density.red, 1, 2e-6, "input gray uses own D1 preview reference");
        passed &= test::near(gray.ap0[0], .1, 2e-6, "no output gray normalization: D1 transmittance is 0.1");
        nlohmann::json rows = nlohmann::json::array();
        float previous = -1;

        for (int i = 0; i <= 100; ++i) {
            const float x = std::clamp(curve.x.front() + (curve.x.back() - curve.x.front()) * i / 100,
                                       std::nextafter(float(native->x.front()), INFINITY),
                                       std::nextafter(float(native->x.back()), -INFINITY));

            const float factor = std::pow(10.f, x - data.monochrome_reference_log_exposure);
            FilmExposure exposure { gray.negative_exposure.red * factor, gray.negative_exposure.green * factor,
                                    gray.negative_exposure.blue * factor };
            const auto result = auto_pipeline.process_negative_exposure(exposure);
            float native_density = NAN;

            passed &= test::check(native->sample(x, native_density) && result.valid,
                                  "native exposure rendering probe valid");
            passed &= test::near(result.negative_status_m_density.red, native_density, 3e-6,
                                 "native monochrome density closes across exposure");
            passed &= test::near(result.ap0[0], std::pow(10.f, -native_density), 3e-6,
                                 "positive native transmittance across exposure");
            passed &= test::check(result.ap0[0] >= previous, "own native reversal polarity preserved");
            previous = result.ap0[0];
            rows.push_back({ { "log10_exposure", x },
                             { "density", result.negative_status_m_density.red },
                             { "ap0", result.ap0 } });
        }

        const auto origin = data.monochrome_reference_log_exposure;
        verified.push_back({ { "stock", stock },
                             { "source_digest", source.source_digest() },
                             { "relative_preview_log_exposure", origin },
                             { "native_density_reference", 1 },
                             { "manufacturer_normal_exposure", false },
                             { "samples", rows } });
    }

    if (argc == 2) {
        std::ofstream out(argv[1]);
        out << verified.dump(2) << '\n';
        passed &= bool(out);
    }

    settings.push_pull_stops = 1;
    passed &= test::check(!pipeline.initialize(settings), "negative push/pull approximation rejected for reversal");
    settings.push_pull_stops = 0;
    settings.print_profile = "kodak-2302";
    passed &= test::check(!pipeline.initialize(settings), "no second film inversion/print permitted for reversal");

    return test::finish(passed,
                        "source-native monochrome reversal engine; scene exposure calibration remains external");
}
