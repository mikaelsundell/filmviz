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
                          "no profile is selected by default");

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

    selection.variant = "standard";
    passed &= test::check(!prepare("good") && error.find("allow_draft") != std::string::npos,
                          "draft input is explicit");
    selection.allow_draft = true;
    passed &= test::check(prepare("good"), "prepare typed negative: " + error);
    passed &= test::check(data.minimum_density.x.front() == 400 && data.minimum_density.x.back() == 700,
                          "native spectral support kept without creating tails");
    passed &= test::near(data.middle_grey_log_exposure, 0, 0, "colour negative middle grey at the aligned origin");

    passed &= test::near(data.characteristic.red_density.sample(0), 1.0, 1e-7, "R read with grey at x = 0");
    passed &= test::near(data.characteristic.green_density.sample(0), 1.0, 1e-7, "G read with grey at x = 0");
    passed &= test::near(data.characteristic.blue_density.sample(0), 1.0, 1e-7, "B read with grey at x = 0");
    passed &= test::check(!prepare("inconsistent-spectra") && error.find("inconsistent") != std::string::npos,
                          "inconsistent gross spectral references rejected without clipping");
    passed &= test::check(!prepare("unaligned") && error.find("x.origin middle_grey") != std::string::npos,
                          "a characteristic must be published with middle grey at x = 0");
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
    passed &= test::check(!prepare("absolute-sensitivity") && error.find("sensitivity units") != std::string::npos,
                          "sensitivity is read only in published relative units");
    passed &= test::check(!prepare("lux-axis") && error.find("relative exposure axis") != std::string::npos,
                          "characteristic is read only on the published relative exposure axis");
    passed &= test::check(prepare("criteria"), "several density criteria: " + error);
    passed &= test::near(data.sensitivity.red_sensitive_log.y.front(), -.9, 1e-6,
                         "the lowest density criterion is used");
    passed &= test::check(!prepare("metadata-mismatch") && error.find("descriptor") != std::string::npos,
                          "metadata cannot reinterpret the packed record");
    passed &= test::check(!prepare("reversal"), "reversal is not silently treated as a negative");
    passed &= test::check(!prepare("ambiguous") && error.find("without a density criterion") != std::string::npos,
                          "ambiguous record blocks preparation");
    passed &= test::check(!prepare("own-net-only") && error.find("d_min") != std::string::npos,
                          "dye curves cannot manufacture an absent gross mask");
    selection.own_dye_total_density = true;
    if (!test::check(prepare("own-net-dyes"), "explicit own-dye approximation accepts published dye shapes: " + error))
        return test::finish(false, "compact profile semantic adapters");

    passed &= test::check(data.minimum_density.x.empty() && data.midscale_density.x.empty(),
                          "own-dye diagnostic deliberately leaves gross references unused");
    passed &= test::near(data.own_negative_dye.cyan_density.y[1], .5, 1e-7,
                         "published dye shape is used as stored");
    passed &= test::check(!prepare("own-gross-dyes") && error.find("semantics") != std::string::npos,
                          "gross dye data cannot silently become a dye shape");

    return test::finish(passed, "compact profile semantic adapters");
}
