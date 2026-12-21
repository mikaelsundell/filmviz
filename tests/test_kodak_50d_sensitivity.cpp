// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "filmstock.h"
#include "test_common.h"

int
main()
{
    FilmStock stock;
    bool passed = test::check(stock.load_profile(FILMVIZ_TEST_RESOURCE_DIR, "kodak-50d"), "native 50D loads");

    if (!passed)
        return 1;

    const auto peak = [](const SampledCurve& c) { return c.x[std::max_element(c.y.begin(), c.y.end()) - c.y.begin()]; };

    const auto& s = stock.sensitivity();

    passed &= test::check(peak(s.blue_sensitive_log) < peak(s.green_sensitive_log)
                              && peak(s.green_sensitive_log) < peak(s.red_sensitive_log),
                          "native record mapping retains blue/green/red peak ordering");
    passed &= test::check(s.blue_sensitive_log.x.front() < s.green_sensitive_log.x.front()
                              && s.green_sensitive_log.x.front() < s.red_sensitive_log.x.front(),
                          "native sensitivity supports retain their spectral ordering");

    return test::finish(passed, "native 50D sensitivity records");
}
