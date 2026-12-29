// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

/**
 * @file test_sensitivity_records.cpp
 * @brief Checks that every colour camera stock maps its sensitivity records to blue, green and red.
 */
#include "compactprofileadapter.h"
#include "profileinventory.h"
#include "test_common.h"
#include <algorithm>

int
main()
{
    const std::string resources = FILMVIZ_TEST_RESOURCE_DIR;
    bool passed = true;
    int checked = 0;

    const auto peak = [](const SampledCurve& c) {
        return c.x[std::max_element(c.y.begin(), c.y.end()) - c.y.begin()];
    };

    for (const auto& stock : ProfileInventory::catalog(resources)) {
        if (stock.function == "print" || stock.image_type != "color")
            continue;

        for (const auto& variant : stock.variants) {
            if (!variant.renderable)
                continue;

            CompactProfileAdapter::Data data;
            std::string error;

            if (!test::check(CompactProfileAdapter::prepare(variant.selection, CompactProfileAdapter::Stage::Negative,
                                                            380, 700, 5, data, error),
                             stock.id + ": " + error))
                continue;

            const auto& s = data.sensitivity;

            passed &= test::check(peak(s.blue_sensitive_log) < peak(s.green_sensitive_log)
                                      && peak(s.green_sensitive_log) < peak(s.red_sensitive_log),
                                  stock.id + ": sensitivity peaks keep blue < green < red order");
            ++checked;
        }
    }

    passed &= test::check(checked >= 35, "every colour camera stock is checked");

    return test::finish(passed, "colour sensitivity record mapping");
}
