// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "compactfilmprofile.h"
#include "compactprofileadapter.h"
#include "filmdyemodel.h"
#include "filmpipeline.h"
#include "profileinventory.h"
#include "statusmdensitometer.h"
#include "test_common.h"
#include <algorithm>

int
main()
{
    bool passed = true;
    int checked = 0;
    const std::string resources = FILMVIZ_TEST_RESOURCE_DIR;

    for (const auto& stock : ProfileInventory::catalog(resources)) {
        for (const auto& variant : stock.variants) {
            if (!variant.renderable || !variant.selection.source_midscale_reference)
                continue;

            ++checked;

            CompactProfileAdapter::Data data;
            CompactFilmProfile native;
            std::string error;

            if (!test::check(native.load(variant.selection.file)
                                 && CompactProfileAdapter::prepare(variant.selection,
                                                                   CompactProfileAdapter::Stage::Negative, 380, 700, 5,
                                                                   data, error),
                             stock.id + ": " + error))
                return 1;
            // Independent native spectral samples, not the prepared characteristic or its roots.
            const CompactFilmProfile::Series *neutral = nullptr, *minimum = nullptr;

            for (const auto& series : native.series()) {
                if (series.kind != "spectral_density" || series.variant_id != variant.id)
                    continue;
                if (series.reference == "midscale_neutral")
                    neutral = &series;
                if (series.reference == "d_min")
                    minimum = &series;
            }

            if (!test::check(neutral && minimum, "native gross spectral references present"))
                return 1;

            SampledCurve measured;

            for (float wavelength = 380; wavelength <= 700; wavelength += 5) {
                float density = 0, base = 0;

                if (neutral->sample(wavelength, density) && minimum->sample(wavelength, base)) {
                    measured.x.push_back(wavelength);
                    measured.y.push_back(density);
                }
            }

            const auto target = StatusMDensitometer().measure(measured);
            const SampledCurve* curves[] = { &data.characteristic.red_density, &data.characteristic.green_density,
                                             &data.characteristic.blue_density };

            for (int c = 0; c < 3; ++c)
                passed &= test::near(curves[c]->sample(0), target[c], 2e-6,
                                     "zero reference equals independently measured native Status-M");

            FilmStock film;
            FilmDyeModel dye;

            passed &= test::check(film.initialize(data.sensitivity, data.characteristic)
                                      && dye.estimate_from_curves(data.minimum_density, data.midscale_density, film,
                                                                  380, 700, 5, 0),
                                  "measured dye model initializes");

            FilmPipeline::Settings settings;

            settings.resources_directory = resources;
            settings.negative_profile = variant.identifier;
            settings.print_profile = "none";
            settings.color_density = -4;

            FilmPipeline pipeline;

            if (!test::check(pipeline.initialize(settings), pipeline.error()))
                return 1;

            const auto result = pipeline.process({ .18f, .18f, .18f });
            const auto spectrum = dye.synthesize_density(result.calibrated_negative_density);

            passed &= test::check(result.valid, "midscale pipeline reference valid");

            for (std::size_t i = 0; i < measured.x.size(); ++i)
                passed &= test::near(spectrum.sample(measured.x[i]), measured.y[i], 1e-5,
                                     "pipeline reference reconstructs native gross neutral spectrum");
        }
    }

    passed &= test::check(checked == 7, "all seven measured-midscale stocks independently verified");

    return test::finish(passed, "source-measured midscale normalization, without manufacturer exposure claims");
}
