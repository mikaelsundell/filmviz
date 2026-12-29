// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

/**
 * @file test_reversal_stocks.cpp
 * @brief Checks every colour reversal stock in the inventory against the same reversal rules.
 */
#include "colorreversalmodel.h"
#include "compactprofileadapter.h"
#include "filmpipeline.h"
#include "printviewer.h"
#include "profileinventory.h"
#include "test_common.h"
#include <set>

namespace {

bool
verify(const ProfileInventory::Stock& stock, const ProfileInventory::Variant& variant, const std::string& resources)
{
    const std::string label = stock.id + "@" + variant.id + ": ";
    CompactProfileAdapter::Data data;
    std::string error;
    bool passed = true;

    if (!CompactProfileAdapter::prepare(variant.selection, CompactProfileAdapter::Stage::Negative, 380, 700, 5, data,
                                        error))
        return test::check(false, label + error);

    passed &= test::check(data.reversal && !data.monochrome, label + "prepared as positive colour reversal");
    passed &= test::check(data.middle_grey_log_exposure == 0 && variant.zero_stop_log_exposure == 0,
                          label + "middle grey sits at the aligned exposure origin");

    // Each record is re-centred where it reaches the Status A of the stock's own neutral.
    StatusADensityCoordinates coordinates;
    StatusADensityCoordinates::Vec3 neutral;
    const auto& reference = data.reversal_dye.visual_neutral_density;

    passed &= test::check(coordinates.initialize(data.reversal_dye), label + "native dye basis initializes");
    passed &= test::check(StatusADensityCoordinates::measure_spectrum(
                              reference, std::max(coordinates.minimum_wavelength(), double(reference.x.front())),
                              std::min(coordinates.maximum_wavelength(), double(reference.x.back())), neutral),
                          label + "own neutral measured in Status A");

    const auto& c = data.characteristic;
    const std::array<const SampledCurve*, 3> curves = { &c.red_density, &c.green_density, &c.blue_density };

    for (int channel = 0; channel < 3; ++channel)
        passed &= test::near(curves[channel]->sample(0), neutral[channel], 1e-5,
                             label + "record reaches its own neutral at the origin");

    // The model develops every point of the common exposure range onto the published curves.
    ColorReversalModel model;

    if (!model.initialize(data.reversal_dye, 380, 700, 5) || !model.prepare_development(c, true))
        return test::check(false, label + "reversal model prepares");

    const float low = std::max({ curves[0]->x.front(), curves[1]->x.front(), curves[2]->x.front() });
    const float high = std::min({ curves[0]->x.back(), curves[1]->x.back(), curves[2]->x.back() });
    std::set<float> points { low, high };

    for (const auto* curve : curves)
        for (float x : curve->x)
            if (x > low && x < high)
                points.insert(x);

    PrintViewer viewer;
    PrintViewer::Settings view;

    view.wavelength_min_nm = model.minimum();
    view.wavelength_max_nm = model.maximum();
    view.wavelength_step_nm = 5;

    if (!viewer.load(resources + "/colorimetry/observers/CIE_xyz_1931_2deg.csv",
                     resources + "/colorimetry/illuminants/CIE_std_illum_D55.csv", view))
        return test::check(false, label + "D55 viewer initializes");

    double first_y = NAN, last_y = NAN, residual = 0;

    for (float x : points) {
        // Each record develops at its own aligned exposure, as a neutral scene would.
        const auto amounts = model.develop({ x, x, x });
        const auto measured = model.measure(amounts);

        residual = std::max({ residual, std::abs(double(measured.red) - curves[0]->sample(x)),
                              std::abs(double(measured.green) - curves[1]->sample(x)),
                              std::abs(double(measured.blue) - curves[2]->sample(x)) });

        auto spectrum = model.synthesize(amounts);

        for (auto& d : spectrum.y)
            d = std::pow(10.f, -d);

        const double y = viewer.view(spectrum).viewed_xyz.y;

        if (std::isnan(first_y))
            first_y = y;

        last_y = y;
    }

    passed &= test::near(residual, 0, 1e-5, label + "developed densities close on the published curves");
    passed &= test::check(last_y > first_y, label + "positive polarity over the exposure range");

    FilmPipeline::Settings settings;

    settings.resources_directory = resources;
    settings.negative_profile = variant.identifier;
    settings.print_profile = "none";

    FilmPipeline pipeline;

    if (!pipeline.initialize(settings))
        return test::check(false, label + pipeline.error());

    const auto grey = pipeline.process({ .18f, .18f, .18f });

    passed &= test::check(grey.valid && !pipeline.negative_density_calibration(),
                          label + "rendered as a positive without negative calibration");
    passed &= test::near(grey.reversal_status_a_density.red, neutral[0], 1e-4, label + "AP0 0.18 develops to own neutral R");
    passed &= test::near(grey.reversal_status_a_density.green, neutral[1], 1e-4,
                         label + "AP0 0.18 develops to own neutral G");
    passed &= test::near(grey.reversal_status_a_density.blue, neutral[2], 1e-4,
                         label + "AP0 0.18 develops to own neutral B");
    passed &= test::check(pipeline.mtf_available(false) == variant.mtf_available
                              && pipeline.grain_available(false) == variant.grain_available,
                          label + "effects follow the published data");

    return passed;
}

}  // namespace

int
main()
{
    const std::string resources = FILMVIZ_TEST_RESOURCE_DIR;
    bool passed = true;
    int checked = 0;

    for (const auto& stock : ProfileInventory::catalog(resources)) {
        if (stock.function != "reversal" || stock.image_type != "color")
            continue;

        for (const auto& variant : stock.variants)
            if (variant.renderable) {
                passed &= verify(stock, variant, resources);
                ++checked;
            }
    }

    passed &= test::check(checked >= 7, "every packaged colour reversal stock is checked");

    return test::finish(passed, "colour reversal stocks: own-neutral alignment, closure and polarity");
}
