// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

/**
 * @file test_monochrome_negatives.cpp
 * @brief Checks every monochrome negative against the same middle-grey and development rules.
 */
#include "compactfilmprofile.h"
#include "compactprofileadapter.h"
#include "filmpipeline.h"
#include "printprofile.h"
#include "profileinventory.h"
#include "test_common.h"
#include <algorithm>
#include <nlohmann/json.hpp>

namespace {

bool
verify_variant(const ProfileInventory::Stock& stock, const ProfileInventory::Variant& variant,
               const std::string& resources, double& origin, std::vector<std::pair<double, float>>& developments)
{
    const std::string label = stock.id + "@" + variant.id + ": ";
    CompactProfileAdapter::Data data;
    std::string error;
    bool passed = true;

    if (!CompactProfileAdapter::prepare(variant.selection, CompactProfileAdapter::Stage::Negative, 380, 700, 5, data,
                                        error))
        return test::check(false, label + error);

    passed &= test::check(data.monochrome && !data.reversal, label + "single-record negative");

    // All developments of one stock share one exposure origin: development changes contrast, not exposure.
    if (std::isnan(origin))
        origin = data.middle_grey_log_exposure;

    passed &= test::near(data.middle_grey_log_exposure, origin, 0, label + "developments share one middle grey");
    passed &= test::near(variant.zero_stop_log_exposure, origin, 1e-6, label + "inventory carries the same origin");

    CompactFilmProfile asset;

    if (!asset.load(variant.selection.file))
        return test::check(false, label + asset.error());

    const auto found = std::find_if(asset.series().begin(), asset.series().end(), [&](const auto& s) {
        return s.kind == "characteristic" && s.variant_id == variant.id;
    });

    if (found == asset.series().end())
        return test::check(false, label + "characteristic present");

    const auto& curve = data.characteristic.red_density;

    passed &= test::check(curve.x.size() == found->x.size(), label + "all native knots retained");

    for (std::size_t k = 0; k < curve.x.size(); ++k) {
        passed &= test::near(curve.x[k], found->x[k], 2e-7, label + "native log exposure unchanged");
        passed &= test::near(curve.y[k], found->y[k], 2e-7, label + "native density unchanged");
    }

    double minutes = 0;

    for (const auto& item : nlohmann::json::parse(asset.metadata_json()).at("variants"))
        if (item.at("id") == variant.id)
            minutes = item.value("development_minutes", 0.0);

    developments.emplace_back(minutes, curve.sample(static_cast<float>(origin)));

    std::vector<std::string> prints = { "none" };

    for (const auto& print : PrintProfileCatalog::profiles(resources))
        if (print.monochrome)
            prints.push_back(print.identifier);

    for (const auto& print : prints) {
        FilmPipeline::Settings settings;

        settings.resources_directory = resources;
        settings.negative_profile = variant.identifier;
        settings.print_profile = print;

        FilmPipeline pipeline;

        if (!pipeline.initialize(settings))
            return test::check(false, label + print + ": " + pipeline.error());

        const auto grey = pipeline.process({ .18f, .18f, .18f });

        passed &= test::check(grey.valid && !pipeline.negative_density_calibration(),
                              label + "silver record bypasses the colour coordinate solve");
        passed &= test::near(grey.negative_status_m_density.red, curve.sample(static_cast<float>(origin)), 2e-6,
                             label + "AP0 0.18 develops at the shared origin");
        passed &= test::check(std::abs(grey.ap0[0] - grey.ap0[1]) < 1e-6f && std::abs(grey.ap0[1] - grey.ap0[2]) < 1e-6f,
                              label + "neutral output");

        if (print == "none")
            passed &= test::near(grey.ap0[0], .18, 2e-6, label + "direct view maps middle grey to 0.18");

        float previous = -1;

        for (int stop = -8; stop <= 8; ++stop) {
            const float scene = .18f * std::exp2(static_cast<float>(stop));
            const auto sample = pipeline.process({ scene, scene, scene });

            passed &= test::check(sample.valid && sample.ap0[0] + 1e-6f >= previous,
                                  label + print + ": positive-view polarity over the scene ramp");
            previous = sample.ap0[0];
        }
    }

    return passed;
}

}  // namespace

int
main()
{
    const std::string resources = FILMVIZ_TEST_RESOURCE_DIR;
    bool passed = true;
    int stocks = 0;

    for (const auto& stock : ProfileInventory::catalog(resources)) {
        if (stock.function != "negative" || stock.image_type != "monochrome")
            continue;

        double origin = NAN;
        std::vector<std::pair<double, float>> developments;

        for (const auto& variant : stock.variants)
            if (variant.renderable)
                passed &= verify_variant(stock, variant, resources, origin, developments);

        ++stocks;

        // Middle grey reaches gross density 1.0 on the middle development by time.
        std::sort(developments.begin(), developments.end());
        passed &= test::near(developments[(developments.size() - 1) / 2].second, 1, 2e-6,
                             stock.id + ": middle development reaches density 1.0 at middle grey");

        for (std::size_t i = 1; i < developments.size(); ++i)
            passed &= test::check(developments[i].second > developments[i - 1].second,
                                  stock.id + ": longer development is denser at middle grey");
    }

    passed &= test::check(stocks >= 2, "every packaged monochrome negative is checked");

    return test::finish(passed, "monochrome negatives: shared middle grey at density 1.0 on the middle development");
}
