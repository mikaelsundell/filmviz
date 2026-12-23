// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "compactfilmprofile.h"
#include "compactprofileadapter.h"
#include "filmpipeline.h"
#include "printprofile.h"
#include "profileinventory.h"
#include "test_common.h"
#include <algorithm>
#include <fstream>
#include <nlohmann/json.hpp>

int
main(int argc, char** argv)
{
    const std::string resources = FILMVIZ_TEST_RESOURCE_DIR;
    bool passed = true;

    nlohmann::json cases = nlohmann::json::array();

    double common_origin = NAN;
    std::array<float, 3> reference_density {};
    int variant_index = 0;

    for (const std::string id : { "plus-x-5231-d96-4m", "plus-x-5231", "plus-x-5231-d96-6m" }) {
        const auto policy = ProfileInventory::selection(resources, id, false);
        CompactProfileAdapter::Data data;
        std::string error;

        if (!CompactProfileAdapter::prepare(policy, CompactProfileAdapter::Stage::Negative, 380, 700, 5, data, error))
            return test::finish(false, error);

        passed &= test::check(data.monochrome && !data.reversal,
                              "native single-record negative, not reversal or colour dye path");
        passed &= test::check(policy.monochrome_reference_variant == "d96-5m"
                                  && policy.monochrome_reference_density == 1,
                              "one explicit own-stock reference development");

        if (std::isnan(common_origin))
            common_origin = data.monochrome_reference_log_exposure;

        passed &= test::near(data.monochrome_reference_log_exposure, common_origin, 0,
                             "development variants share one native exposure reference");

        CompactFilmProfile asset;

        if (!asset.load(policy.file))
            return test::finish(false, asset.error());

        const auto found = std::find_if(asset.series().begin(), asset.series().end(), [&](const auto& s) {
            return s.kind == "characteristic" && s.variant_id == policy.variant;
        });

        if (found == asset.series().end())
            return 1;

        const auto& curve = data.characteristic.red_density;

        passed &= test::check(found->measurement_system == "ISO_Status_M_blue" && found->reference == "gross",
                              "own Status-M blue density remains gross");
        passed &= test::check(curve.x.size() == found->x.size(), "all native knots retained");

        for (std::size_t k = 0; k < curve.x.size(); ++k) {
            passed &= test::near(curve.x[k], found->x[k], 2e-7, "native log exposure unchanged");
            passed &= test::near(curve.y[k], found->y[k], 2e-7, "native measured density unchanged");
        }

        passed &= test::check(curve.x.front() > -2.81 && curve.x.front() < -2.79 && curve.x.back() > -.001
                                  && curve.x.back() < .001,
                              "original source path endpoints, no synthesized shoulder or gamma tail");
        reference_density[variant_index++] = curve.sample(common_origin);
        passed &= test::near(data.grain.sigma[0].y.front(), .010, 1e-8,
                             "own RMS 10 through explicit constant-sigma approximation");
        passed &= test::check(data.mtf[0].valid_knots()
                                  && *std::max_element(data.mtf[0].y.begin(), data.mtf[0].y.end()) > 1,
                              "own photographic MTF retains response above 100 percent");

        std::vector<std::string> prints = { "none" };

        for (const auto& print : PrintProfileCatalog::profiles(resources))
            if (print.monochrome)
                prints.push_back(print.identifier);
        for (const auto& print : prints) {
            FilmPipeline::Settings settings;
            settings.resources_directory = resources;
            settings.negative_profile = id;
            settings.print_profile = print;
            FilmPipeline pipeline;

            if (!pipeline.initialize(settings))
                return test::finish(false, pipeline.error());

            passed &= test::check(!pipeline.negative_density_calibration(),
                                  "silver record bypasses colour Status-M coordinate solve");

            const auto gray = pipeline.process({ .18f, .18f, .18f });

            passed &= test::check(gray.valid && pipeline.grain_available(false) && pipeline.mtf_available(false),
                                  "native stock and explicitly reused control effects initialize");
            passed &= test::near(gray.negative_status_m_density.red, curve.sample(common_origin), 2e-6,
                                 "own selected development at shared scene exposure");
            passed &= test::near(gray.ap0[0], .18, 2e-6, "existing monochrome viewing convention retained");
            nlohmann::json rows = nlohmann::json::array();
            float previous = -1;

            for (int i = 0; i <= 100; ++i) {
                const float x = std::clamp(curve.x.front() + (curve.x.back() - curve.x.front()) * i / 100,
                                           std::nextafter(float(found->x.front()), INFINITY),
                                           std::nextafter(float(found->x.back()), -INFINITY));

                const float factor = std::pow(10.f, x - common_origin);
                const FilmExposure exposure = { gray.negative_exposure.red * factor,
                                                gray.negative_exposure.green * factor,
                                                gray.negative_exposure.blue * factor };
                const auto result = pipeline.process_negative_exposure(exposure);
                float native = NAN;

                passed &= test::check(found->sample(x, native) && result.valid,
                                      "native exposure rendering probe valid");
                passed &= test::near(result.negative_status_m_density.red, native, 3e-6,
                                     "own characteristic density across measured exposure domain");

                if (print == "none")
                    passed &= test::near(result.ap0[0], .18 * std::pow(10., native - curve.sample(common_origin)), 3e-6,
                                         "established monochrome direct view without negative-base subtraction");

                passed &= test::check(result.ap0[0] >= previous, "negative with positive-view polarity preserved");
                previous = result.ap0[0];

                const auto noisy = pipeline.process_density_noise(result, { .01f, .01f, .01f }, {});

                passed &= test::check(noisy.valid && noisy.ap0[0] + 1e-7 >= result.ap0[0],
                                      "negative density noise has correct positive-view direction");
                rows.push_back({ { "log10_exposure", x },
                                 { "density", result.negative_status_m_density.red },
                                 { "print_density", result.print_density.red },
                                 { "ap0", result.ap0 } });
            }

            cases.push_back({ { "identifier", id },
                              { "variant", policy.variant },
                              { "source_digest", asset.source_digest() },
                              { "print", print },
                              { "common_preview_log_exposure", common_origin },
                              { "reference_density", curve.sample(common_origin) },
                              { "samples", rows } });
        }

        auto invalid = policy;
        invalid.monochrome_reference_variant = "recommended_control";

        passed &= test::check(!CompactProfileAdapter::prepare(invalid, CompactProfileAdapter::Stage::Negative, 380, 700,
                                                              5, data, error),
                              "no invented characteristic for auxiliary recommended control");
        invalid = policy;
        invalid.monochrome_reference_variant = "missing";
        passed &= test::check(!CompactProfileAdapter::prepare(invalid, CompactProfileAdapter::Stage::Negative, 380, 700,
                                                              5, data, error),
                              "missing reference development never substituted");
    }

    passed &= test::check(reference_density[0] < reference_density[1] && reference_density[1] < reference_density[2],
                          "measured development density differences preserved at common exposure");
    passed &= test::near(reference_density[1], 1, 2e-6, "only own 5-minute reference defines relative D1 origin");

    if (argc == 2) {
        std::ofstream out(argv[1]);
        out << nlohmann::json({ { "cases", cases }, { "manufacturer_normal_exposure", false } }).dump(2) << '\n';
        passed &= bool(out);
    }

    return test::finish(
        passed, "Plus-X own measured D-96 variants, common relative preview reference and monochrome print support");
}
