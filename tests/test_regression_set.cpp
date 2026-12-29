// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "filmpipeline.h"
#include "runtimeprofiles.h"
#include "test_common.h"

int
main()
{
    FilmPipeline::Settings settings;

    settings.resources_directory = FILMVIZ_TEST_RESOURCE_DIR;

    FilmPipeline catalog, explicit_native, uncached;
    bool passed = test::check(catalog.initialize(settings), "default native pipeline initializes");

    settings.compact_negative = RuntimeProfiles::negative(settings.resources_directory, settings.negative_profile);
    settings.compact_print = RuntimeProfiles::print(settings.resources_directory, settings.print_profile);
    settings.negative_zero_stop_log_exposure = catalog.settings().negative_zero_stop_log_exposure;
    passed &= test::check(explicit_native.initialize(settings), "explicit native pipeline initializes");
    settings.prepared_profile_tables = false;
    passed &= test::check(uncached.initialize(settings), "native evaluation initializes");

    if (!passed)
        return 1;

    for (int b = 0; b < 5; ++b)
        for (int g = 0; g < 5; ++g)
            for (int r = 0; r < 5; ++r) {
                const std::array<float, 3> input = { r * .25f, g * .25f, b * .25f };
                const auto a = catalog.process(input), again = catalog.process(input),
                           e = explicit_native.process(input), u = uncached.process(input);

                passed &= test::check(a.valid && again.valid && e.valid && u.valid && a.ap0 == again.ap0
                                          && a.ap0 == e.ap0 && a.ap0 == u.ap0,
                                      "catalog/explicit/prepared/native routes agree deterministically");
            }

    return test::finish(passed, "native pipeline regression invariants; historical CSV stamps unchanged");
}
