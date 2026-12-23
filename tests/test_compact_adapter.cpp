// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "compactprofileadapter.h"
#include "filmpipeline.h"
#include "imageprocessor.h"
#include "test_common.h"
#include <cmath>

#include <filesystem>

int
main(int argc, char** argv)
{
    bool passed = true;
    FilmPipeline::Settings defaults;

    passed &= test::check(defaults.compact_negative.file.empty() && defaults.compact_print.file.empty(),
                          "CSV stays the default");

    CompactProfileSelection selection;
    CompactProfileAdapter::Data data;
    std::string error;
    const auto prepare = [&](const char* name) {
        if (argc > 1)
            selection.file = (std::filesystem::path(argv[1]) / (std::string(name) + ".fvprofile")).string();

        return CompactProfileAdapter::prepare(selection, CompactProfileAdapter::Stage::Negative, 380, 700, 5, data,
                                              error);
    };

    if (!CompactProfileAdapter::available()) {
        passed &= test::check(!prepare("good") && error.find("build time") != std::string::npos,
                              "disabled feature fails explicitly");

        return test::finish(passed, "compact adapters disabled by default");
    }

    if (argc < 2)
        return 1;

    selection.variant = "standard-negative";
    selection.preserve_native_density_support = true;
    passed &= test::check(!prepare("good") && error.find("allow_draft") != std::string::npos,
                          "draft input is explicit");
    selection.allow_draft = true;
    passed &= test::check(prepare("good"), "prepare typed negative: " + error);
    passed &= test::check(data.minimum_density.x.front() == 400 && data.minimum_density.x.back() == 700,
                          "preserve native support without creating spectral tails");
    passed &= test::check(!prepare("inconsistent-spectra") && error.find("inconsistent") != std::string::npos,
                          "inconsistent gross spectral references rejected without clipping");
    selection.source_midscale_reference = true;
    passed &= test::check(!prepare("midscale-outside") && error.find("crossing") != std::string::npos,
                          "midscale normalization never extrapolates characteristic roots");
    passed &= test::check(!prepare("midscale-multiple") && error.find("decreasing") != std::string::npos,
                          "ambiguous midscale crossings are rejected");
    selection.source_midscale_reference = false;
    selection.preserve_native_density_support = false;
    passed &= test::check(!prepare("good") && error.find("coverage") != std::string::npos && data.id.empty(),
                          "missing support blocks and clears result");
    selection.hold_spectral_density_endpoints = true;
    passed &= test::check(prepare("good") && data.minimum_density.x.size() == 65, "explicit diagnostic endpoint hold");
    passed &= test::near(data.minimum_density.y.front(), .05, 1e-7, "held endpoint matches native endpoint");
    selection.preserve_native_density_support = true;
    passed &= test::check(!prepare("good") && error.find("choose one") != std::string::npos,
                          "conflicting support policies rejected");
    selection.hold_spectral_density_endpoints = false;
    passed &= test::check(!prepare("wrong-system") && error.find("density system") != std::string::npos,
                          "do not reinterpret density systems");
    passed &= test::check(!prepare("normalized-density") && error.find("normalized shape") != std::string::npos,
                          "no invented absolute dye spectrum");
    passed &= test::check(!prepare("relative") && error.find("relative sensitivity") != std::string::npos,
                          "relative sensitivity needs explicit policy");
    selection.allow_relative_sensitivity = true;
    passed &= test::check(prepare("relative"), "allow explicit reference-balanced sensitivity policy");
    selection.allow_relative_sensitivity = false;
    passed &= test::check(!prepare("stops") && error.find("explicit mapping") != std::string::npos,
                          "no universal stops anchor");
    selection.relative_camera_stops = true;
    passed &= test::check(prepare("stops"), "relative stop axis needs no absolute exposure anchor");
    passed &= test::near(data.characteristic.red_density.x.front(), -std::log10(2.0), 1e-6,
                         "native stop converts to log10 exposure ratio exactly");
    selection.relative_camera_stops = false;
    selection.stop_zero_log_exposure = -.515;
    selection.log_exposure_per_stop = .3;
    passed &= test::check(prepare("stops"), "caller-supplied diagnostic exposure mapping");
    passed &= test::near(data.characteristic.red_density.x.front(), -.815, 1e-6,
                         "mapping applies to independent coordinate only");
    selection.stop_zero_log_exposure = selection.log_exposure_per_stop = std::numeric_limits<double>::quiet_NaN();
    passed &= test::check(prepare("mapped"), "source-observed mapping");
    selection.stop_zero_log_exposure = -.1;
    passed &= test::check(!prepare("mapped") && error.find("conflicts") != std::string::npos,
                          "legacy caller assumptions cannot override source mapping");
    selection.stop_zero_log_exposure = std::numeric_limits<double>::quiet_NaN();
    passed &= test::check(!prepare("inconsistent-mapping"), "inconsistent source mapping blocks preparation");
    passed &= test::check(!prepare("metadata-mismatch") && error.find("descriptor") != std::string::npos,
                          "metadata cannot reinterpret the packed record");
    passed &= test::check(!prepare("reversal"), "reversal is not silently treated as a negative");
    passed &= test::check(!prepare("ambiguous") && error.find("ambiguous") != std::string::npos,
                          "ambiguous record blocks preparation");
    selection.sensitivity_role = "spectral_sensitivity";
    passed &= test::check(prepare("ambiguous"), "explicit role resolves a documented selection");
    passed &= test::check(!prepare("own-net-only") && error.find("d_min") != std::string::npos,
                          "net dye curves cannot manufacture an absent gross mask");
    selection.own_dye_total_density = true;
    passed &= test::check(prepare("own-net-dyes"), "explicit own-dye approximation accepts published net shapes");
    passed &= test::check(data.minimum_density.x.empty() && data.midscale_density.x.empty(),
                          "own-dye diagnostic deliberately leaves gross references unused");
    passed &= test::near(data.own_negative_dye.cyan_density.y[1], .5, 1e-7,
                         "net source shape is neither normalized nor base-subtracted again");
    passed &= test::check(!prepare("own-gross-dyes") && error.find("semantics") != std::string::npos,
                          "gross dye data cannot silently become a net shape");

    return test::finish(passed, "compact profile semantic adapters");
}
