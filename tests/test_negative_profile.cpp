// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "filmstock.h"
#include "negativeprofile.h"
#include "test_common.h"

int
main()
{
    bool passed = true;

    for (const auto& profile : NegativeProfileCatalog::profiles()) {
        FilmStock stock(profile.display_name);

        if (!profile.renderable) {
            passed &= test::check(!stock.load_profile(FILMVIZ_TEST_RESOURCE_DIR, profile.identifier),
                                  "unconfigured stock is rejected without substitution: " + profile.identifier);
            continue;
        }

        passed &= test::check(stock.load_profile(FILMVIZ_TEST_RESOURCE_DIR, profile.identifier),
                              "native stock loads: " + profile.identifier);

        if (!stock.valid())
            continue;

        for (const auto& validation : stock.validate_interpolation(1e-5f))
            passed &= test::check(validation.passed, "native knots retained: " + validation.name);
    }

    return test::finish(passed, "native negative profiles");
}
