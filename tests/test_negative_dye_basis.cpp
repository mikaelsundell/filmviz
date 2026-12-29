// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "filmdensitycalibration.h"
#include "filmpipeline.h"
#include "negative_basis_fixture.h"
#include "negativeprofile.h"
#include "runtimeprofiles.h"
#include <cmath>
#include <iostream>
#include <stdexcept>

static void
require(bool condition, const std::string& message)
{
    if (!condition)
        throw std::runtime_error(message);
}

int
main()
{
    try {
        for (const auto* stock : { "vision200t5274", "vision800t5289" }) {
            const auto* profile = NegativeProfileCatalog::find(stock, FILMVIZ_TEST_RESOURCE_DIR);

            require(profile && profile->renderable,
                    "Verified gross-reference stock still uses the total-density approximation");

            auto selected = RuntimeProfiles::negative(FILMVIZ_TEST_RESOURCE_DIR, stock);
            CompactProfileAdapter::Data data;
            std::string error;

            require(CompactProfileAdapter::prepare(selected, CompactProfileAdapter::Stage::Negative, 380, 700, 5, data,
                                                   error),
                    error);
            require(data.minimum_density.valid_knots() && data.midscale_density.valid_knots(),
                    "Verified own source gross references missing");

            FilmPipeline::Settings settings;

            settings.resources_directory = FILMVIZ_TEST_RESOURCE_DIR;
            settings.negative_profile = stock;
            settings.print_profile = "none";

            FilmPipeline unprinted;

            require(unprinted.initialize(settings), unprinted.error());

            for (const auto* printing : { "kodak-2383", "kodak-2393", "exrprint5386" })
                for (float trim : { -4.0f, 0.0f }) {
                    settings.print_profile = printing;
                    settings.color_density = trim;

                    FilmPipeline pipeline;

                    require(pipeline.initialize(settings), pipeline.error());
                    require(pipeline.grain_available() && profile->mtf_available,
                            "Own-source effect qualifications changed");

                    double previous = -1;

                    for (int stop = -8; stop <= 8; ++stop) {
                        const float y = .18f * std::exp2(float(stop));
                        const auto result = pipeline.process({ y, y, y });

                        require(result.valid, "Invalid shipping neutral");

                        const double luminance = .3439664498 * result.ap0[0] + .7281660966 * result.ap0[1]
                                                 - .0721325464 * result.ap0[2];

                        // Published toes keep their measured wiggles (a few 1e-4 density near D-min), so a
                        // reversal within 1% of the luminance there is source data, not a model fault.
                        require(std::isfinite(luminance) && luminance >= previous * (1 - 1e-2),
                                "Shipping neutral luminance reverses");
                        previous = luminance;

                        if (trim == -4) {
                            const auto solved = pipeline.negative_density_calibration()->solve(
                                result.negative_status_m_density);
                            // Published finite toes and spectral minima are separate
                            // measurements. Preserve stationary boundary projections.
                            require(solved.valid && (solved.converged || solved.stationary),
                                    "Own-source neutral solve is invalid or unresolved");

                            if (stop == 0)
                                require(solved.converged, "Reference anchor does not close");
                        }
                    }
                }
        }

        NegativeBasisFixture fixture(FILMVIZ_TEST_RESOURCE_DIR);

        for (const auto* stock : { "vision200t5274", "kodak-500t", "kodak-50d", "vision320t5277" }) {
            auto selection = RuntimeProfiles::negative(fixture.root.string(), stock);

            require(selection.own_dye_total_density, "Fixture did not opt in");

            CompactProfileAdapter::Data data;
            std::string error;

            require(CompactProfileAdapter::prepare(selection, CompactProfileAdapter::Stage::Negative, 380, 700, 5, data,
                                                   error),
                    error);
            require(data.minimum_density.x.empty() && data.midscale_density.x.empty(), "Fabricated gross references");

            FilmPipeline::Settings settings;

            settings.resources_directory = fixture.root.string();
            settings.negative_profile = stock;
            settings.print_profile = "kodak-2383";
            settings.color_density = -4;

            FilmPipeline prepared, native;

            require(prepared.initialize(settings), prepared.error());
            settings.prepared_profile_tables = false;
            require(native.initialize(settings), native.error());
            require(!prepared.grain_available(), "Unverified diagnostic grain enabled");

            for (double value : prepared.negative_density_calibration()->zero_target())
                require(value == 0, "Diagnostic origin is being presented as a measured stock anchor");

            for (float r : { 0.0f, .02f, .18f, .5f, 1.0f })
                for (float g : { 0.0f, .02f, .18f, .5f, 1.0f })
                    for (float b : { 0.0f, .02f, .18f, .5f, 1.0f }) {
                        const auto a = prepared.process({ r, g, b }), n = native.process({ r, g, b });

                        require(a.valid && n.valid && a.ap0 == n.ap0, "Nonfinite or unequal prepared render");

                        const auto solved = prepared.negative_density_calibration()->solve(a.negative_status_m_density);

                        require(solved.valid && (solved.converged || solved.stationary), "Unresolved diagnostic solve");

                        const float target[] = { a.negative_status_m_density.red, a.negative_status_m_density.green,
                                                 a.negative_status_m_density.blue };

                        for (int c = 0; c < 3; ++c)
                            require(std::abs(solved.desired_status_m[c] - target[c]) < 1e-6,
                                    "Diagnostic borrowed a spectral-anchor density offset");
                    }
        }

        std::cout << "Own-dye diagnostic, source isolation, absolute targets and exact preparation verified\n";

        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
