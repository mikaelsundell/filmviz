// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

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

    for (const char* uncalibrated : { "kodak-2393", "exrprint5386" }) {
        CompactProfileSelection selection;

        selection.file = (resource_root / "profiles/native" / (std::string(uncalibrated) + ".fvprofile")).string();
        selection.variant = std::string(uncalibrated) == "kodak-2393" ? "standard" : "standard-print";
        selection.allow_draft = true;
        selection.preserve_native_density_support = true;

        CompactProfileAdapter::Data data;
        std::string error;

        passed &= test::check(!CompactProfileAdapter::prepare(selection, CompactProfileAdapter::Stage::Print, 380, 700,
                                                              5, data, error)
                                  && error.find("calibration") != std::string::npos,
                              "uncalibrated print never borrows 2383 amplitudes: " + std::string(uncalibrated));
    }

    for (const char* stock : { "vision200t5274", "vision800t5289" }) {
        const auto selection = RuntimeProfiles::negative(resource_root.string(), stock);
        CompactProfileAdapter::Data data;
        std::string error;

        passed &= test::check(!selection.own_dye_total_density
                                  && CompactProfileAdapter::prepare(selection, CompactProfileAdapter::Stage::Negative,
                                                                    380, 700, 5, data, error),
                              std::string(stock) + " uses its verified own source gross references: " + error);
        passed &= test::check(data.minimum_density.valid_knots() && data.midscale_density.valid_knots()
                                  && data.mtf[0].valid_knots(),
                              "Own gross spectra and MTF retained");
        passed &= test::check(data.grain.density[0].valid_knots(), "5274 and 5289 own-source grain retained");
    }

    {
        CompactProfileSelection selection;

        selection.file = (resource_root / "profiles/native/vision_expression500t5284.fvprofile").string();
        selection.variant = "standard-negative";
        selection.allow_draft = true;
        selection.preserve_native_density_support = true;

        CompactProfileAdapter::Data data;
        std::string error;

        passed &= test::check(!CompactProfileAdapter::prepare(selection, CompactProfileAdapter::Stage::Negative, 380,
                                                              700, 5, data, error)
                                  && error.find("ambiguous characteristic") != std::string::npos,
                              "two own characteristic representations require explicit selection: " + error);
        selection.characteristic_group = "characteristic_log_exposure";
        passed &= test::check(CompactProfileAdapter::prepare(selection, CompactProfileAdapter::Stage::Negative, 380,
                                                             700, 5, data, error),
                              "explicit own logH characteristic group prepares: " + error);
        selection.characteristic_group = "not-a-source-group";
        passed &= test::check(!CompactProfileAdapter::prepare(selection, CompactProfileAdapter::Stage::Negative, 380,
                                                              700, 5, data, error)
                                  && error.find("missing characteristic") != std::string::npos,
                              "unknown characteristic group cannot silently choose another representation: " + error);
    }

    FilmPipeline::Settings missing;

    missing.resources_directory = FILMVIZ_TEST_RESOURCE_DIR;
    missing.compact_negative.file = "missing-native-package";
    missing.compact_negative.variant = "standard";

    FilmPipeline fail;

    passed &= test::check(!fail.initialize(missing), "missing native asset cannot fall back to CSV");

    return test::finish(passed, "native stock/effects/backend integration");
}
