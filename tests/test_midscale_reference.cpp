// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

/**
 * @file test_midscale_reference.cpp
 * @brief Checks that every colour negative's dye basis reconstructs its own measured midscale neutral.
 */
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
            if (!variant.renderable || stock.function != "negative" || stock.image_type != "color")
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
            FilmStock film;
            FilmDyeModel dye;

            passed &= test::check(film.initialize(data.sensitivity, data.characteristic)
                                      && dye.estimate_from_curves(data.minimum_density, data.midscale_density, film,
                                                                  380, 700, 5, 0),
                                  "measured dye model initializes");

            // Middle grey is an exposure placement; the spectral basis is anchored on the neutral's own
            // Status M densities, whatever exposure reaches them.
            const auto anchor = dye.diagnostics().calibration_record_density;

            passed &= test::near(anchor.red, target[0], 1e-6, "basis anchored at the neutral's Status M (R)");
            passed &= test::near(anchor.green, target[1], 1e-6, "basis anchored at the neutral's Status M (G)");
            passed &= test::near(anchor.blue, target[2], 1e-6, "basis anchored at the neutral's Status M (B)");

            const auto spectrum = dye.synthesize_density(anchor);

            for (std::size_t i = 0; i < measured.x.size(); ++i)
                passed &= test::near(spectrum.sample(measured.x[i]), measured.y[i], 1e-5,
                                     "neutral Status M reconstructs native gross neutral spectrum");
        }
    }

    passed &= test::check(checked >= 30, "every colour negative independently verified");

    return test::finish(passed, "colour negatives: the dye basis reconstructs the measured midscale neutral");
}
