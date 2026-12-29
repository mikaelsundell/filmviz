// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

/**
 * @file test_native_profiles.cpp
 * @brief Checks every packaged stock through the native pipeline, effects and cache identity.
 */
#include "compactfilmprofile.h"
#include "filmdirectdata.h"
#include "filmpipeline.h"
#include "monochromeprintmodel.h"
#include "runtimeprofiles.h"
#include "spatialresponsemodel.h"
#include "test_common.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>

int
main()
{
    bool passed = true;

    for (const auto& negative : NegativeProfileCatalog::profiles()) {
        for (const auto& print : PrintProfileCatalog::profiles()) {
            if (!negative.renderable || negative.reversal || !print.renderable
                || negative.monochrome != print.monochrome)
                continue;

            FilmPipeline::Settings settings;

            settings.resources_directory = FILMVIZ_TEST_RESOURCE_DIR;
            settings.negative_profile = negative.identifier;
            settings.print_profile = print.identifier;
            settings.negative_bleach_bypass = .2f;
            settings.print_bleach_bypass = .1f;
            settings.negative_flash_percent = .3f;
            settings.print_flash_percent = .1f;

            FilmPipeline pipeline;

            passed &= test::check(pipeline.initialize(settings),
                                  negative.identifier + " / " + print.identifier + ": " + pipeline.error());

            if (!pipeline.valid())
                continue;

            const auto gray = pipeline.process({ .18f, .18f, .18f }), red = pipeline.process({ 1, 0, 0 });

            passed &= test::check(gray.valid && red.valid, "native effect path renders finite outputs");
            passed &= test::check((negative.grain_available ? gray.negative_granularity_sigma.red > 0
                                                            : gray.negative_granularity_sigma.red == 0)
                                      && gray.print_granularity_sigma.red > 0,
                                  "native grain remains available");

            FilmPipeline::GrainResponse response;

            passed &= test::check(pipeline.grain_response(gray, false, response),
                                  "native downstream grain response is available");

            FilmDirectData direct;

            passed &= test::check(pipeline.direct_data(direct) && direct.valid(), "native GPU tables export");

            SpatialResponseModel spatial;

            passed &= test::check(pipeline.spatial_response(spatial), "native MTF available");

            std::vector<float> pixels(32 * 8 * 3, .18f);

            pixels[(4 * 32 + 16) * 3] = 1;

            SpatialResponseModel::Settings mtf;

            mtf.negative_amount = negative.mtf_available ? 1 : 0;
            mtf.print_amount = 1;
            passed &= test::check(spatial.apply(pixels, 32, 8, mtf), "native MTF filtering runs");

            if (!negative.mtf_available) {
                mtf.negative_amount = 1;
                passed &= test::check(!spatial.apply(pixels, 32, 8, mtf),
                                      "missing negative MTF rejected; CTF never substituted");
                mtf.negative_amount = 0;
                passed &= test::check(spatial.apply(pixels, 32, 8, mtf),
                                      "measured print MTF remains independently available");
            }
        }
    }

    const SampledCurve wiggle { { -2, -1, 0, 1, 2 }, { .1f, .09f, .7f, 1.3f, 1.299f } };
    MonochromePrintModel print;

    passed &= test::check(print.initialize(wiggle, .18f) && print.characteristic().y == wiggle.y,
                          "native print wiggles are preserved, not fitted away");
    passed &= test::near(print.viewed_signal(print.density(1, 1, 25, 0, 0)), .18, 1e-6,
                         "piecewise native print anchor closes despite toe/shoulder wiggles");

    for (const char* stock : { "verita-200d", "kodak-50d", "exr-50d-5245", "double-x-5222" }) {
        FilmPipeline::Settings direct;

        direct.resources_directory = FILMVIZ_TEST_RESOURCE_DIR;
        direct.negative_profile = stock;
        direct.print_profile = "none";

        FilmPipeline native;
        FilmDirectData data;

        passed &= test::check(native.initialize(direct) && native.direct_data(data) && data.valid(),
                              "unprinted native GPU data exports");
    }

    const std::filesystem::path resource_root = FILMVIZ_TEST_RESOURCE_DIR;
    const auto temporary = std::filesystem::temp_directory_path()
                           / ("filmviz-native-cache-"
                              + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));

    const auto native = temporary / "profiles/native";

    std::filesystem::create_directories(temporary / "profiles");
    std::filesystem::copy(resource_root / "profiles/native", native, std::filesystem::copy_options::recursive);
    std::filesystem::copy_file(resource_root / "profiles/renderer-policies.json",
                               temporary / "profiles/renderer-policies.json");

    const auto before = RuntimeProfiles::fingerprint(temporary.string(), "verita-200d", "kodak-2383");

    nlohmann::json manifest;
    {
        std::ifstream input(native / "catalog.json");

        input >> manifest;
    }

    for (auto& profile : manifest["profiles"])
        if (profile["id"] == "verita200d5206")
            profile["asset_sha256"] = std::string(64, 'a');

    {
        std::ofstream output(native / "catalog.json");

        output << manifest;
    }

    const auto after = RuntimeProfiles::fingerprint(temporary.string(), "verita-200d", "kodak-2383");

    passed &= test::check(!before.empty() && !after.empty() && before != after,
                          "native asset digest changes invalidate cached transform identity");
    std::filesystem::remove(native / "verita200d5206.fvprofile");
    passed &= test::check(RuntimeProfiles::fingerprint(temporary.string(), "verita-200d", "kodak-2383").empty(),
                          "missing native package cannot use a cached transform");
    std::filesystem::remove_all(temporary);

    // Where a variant publishes the characteristic on more than one chart, the widest exposure domain is used.
    for (const auto& negative : NegativeProfileCatalog::profiles()) {
        if (!negative.renderable)
            continue;

        const auto selection = RuntimeProfiles::negative(resource_root.string(), negative.identifier);
        CompactFilmProfile asset;
        CompactProfileAdapter::Data data;
        std::string error;

        if (!test::check(asset.load(selection.file)
                             && CompactProfileAdapter::prepare(selection, CompactProfileAdapter::Stage::Negative, 380,
                                                               700, 5, data, error),
                         negative.identifier + ": " + error))
            continue;

        const std::string record = negative.monochrome ? "monochrome" : "G";
        double widest = 0;

        for (const auto& series : asset.series())
            if (series.kind == "characteristic" && series.variant_id == selection.variant && series.record == record)
                widest = std::max(widest, series.x.back() - series.x.front());

        const auto& green = data.characteristic.green_density;

        passed &= test::near(green.x.back() - green.x.front(), widest, 1e-5,
                             negative.identifier + ": the widest characteristic chart is used");
    }

    FilmPipeline::Settings missing;

    missing.resources_directory = FILMVIZ_TEST_RESOURCE_DIR;
    missing.compact_negative.file = "missing-native-package";
    missing.compact_negative.variant = "standard";

    FilmPipeline fail;

    passed &= test::check(!fail.initialize(missing), "a missing native asset fails explicitly");

    return test::finish(passed, "native stock/effects/backend integration");
}
