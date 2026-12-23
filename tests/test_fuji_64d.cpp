// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "compactfilmprofile.h"
#include "compactprofileadapter.h"
#include "filmpipeline.h"
#include "profileinventory.h"
#include "test_common.h"
#include <algorithm>

int
main()
{
    const std::string resources = FILMVIZ_TEST_RESOURCE_DIR;
    auto policy = ProfileInventory::selection(resources, "fuji64d", false);
    bool passed = true;
    CompactFilmProfile asset;
    CompactProfileAdapter::Data data, shifted;
    std::string error;

    if (!asset.load(policy.file)
        || !CompactProfileAdapter::prepare(policy, CompactProfileAdapter::Stage::Negative, 380, 700, 5, data, error))
        return test::finish(false, error);

    passed &= test::check(policy.source_midscale_reference && policy.source_log_exposure_per_coordinate > 0,
                          "explicit qualified interval scale with own-neutral placement");

    const SampledCurve* curves[] = { &data.characteristic.red_density, &data.characteristic.green_density,
                                     &data.characteristic.blue_density };

    int channel = 0;

    for (const std::string record : { "R", "G", "B" }) {
        const auto found = std::find_if(asset.series().begin(), asset.series().end(), [&](const auto& s) {
            return s.kind == "characteristic" && s.record == record;
        });

        if (found == asset.series().end())
            return 1;

        passed &= test::check(found->x_quantity == "source_coordinate" && found->x_unit == "rotated_source_pdf_point",
                              "native ambiguous absolute axis stays raw, not rewritten to invented logH");

        const auto& curve = *curves[channel++];
        passed &= test::check(curve.x.size() == found->x.size(), "all native source knots retained");

        for (std::size_t k = 0; k < curve.x.size(); ++k) {
            passed &= test::near(curve.y[k], found->y[k], 2e-7, "own measured Status-M density unchanged");
            passed &= test::near(curve.x[k] - curve.x.front(),
                                 (found->x[k] - found->x.front()) * policy.source_log_exposure_per_coordinate, 5e-7,
                                 "source-relative intervals use own physical tick scale");
        }
    }

    auto arbitrary = policy;
    arbitrary.source_exposure_coordinate_origin += 100;

    if (!CompactProfileAdapter::prepare(arbitrary, CompactProfileAdapter::Stage::Negative, 380, 700, 5, shifted, error))
        return test::finish(false, error);

    const SampledCurve* shifted_curves[] = { &shifted.characteristic.red_density, &shifted.characteristic.green_density,
                                             &shifted.characteristic.blue_density };

    for (int c = 0; c < 3; ++c)
        for (std::size_t i = 0; i < curves[c]->x.size(); ++i)
            passed &= test::near(curves[c]->x[i], shifted_curves[c]->x[i], 1e-6,
                                 "own-midscale normalization removes arbitrary absolute coordinate placement");

    for (auto invalid : { 0.0, -1.0, double(INFINITY) }) {
        arbitrary = policy;
        arbitrary.source_log_exposure_per_coordinate = invalid;
        passed &= test::check(!CompactProfileAdapter::prepare(arbitrary, CompactProfileAdapter::Stage::Negative, 380,
                                                              700, 5, shifted, error),
                              "invalid interval scale rejected");
    }

    arbitrary = policy;
    arbitrary.source_midscale_reference = false;
    passed &= test::check(!CompactProfileAdapter::prepare(arbitrary, CompactProfileAdapter::Stage::Negative, 380, 700,
                                                          5, shifted, error),
                          "qualified interval scale cannot silently become an absolute camera calibration");

    FilmPipeline::Settings settings;
    settings.resources_directory = resources;
    settings.negative_profile = "fuji64d";
    settings.print_profile = "kodak-2383";
    FilmPipeline pipeline;
    if (!pipeline.initialize(settings))
        return test::finish(false, pipeline.error());

    passed &= test::check(!pipeline.mtf_available(false) && pipeline.grain_available(false),
                          "source CTF is not MTF; published scalar grain retained");
    passed &= test::near(data.grain.sigma[0].y.front(), .0025, 1e-9,
                         "RMS 2.5 means sigma 0.0025, not a 2.5 multiplier");

    for (float level : { 0.f, .001f, .02f, .18f, .5f, 1.f, 4.f })
        passed &= test::check(pipeline.process({ level, level, level }).valid,
                              "finite native render across scene ramp");

    return test::finish(
        passed,
        "Fuji F-64D own exposure intervals and spectral-midscale normalization without repaired absolute labels");
}
