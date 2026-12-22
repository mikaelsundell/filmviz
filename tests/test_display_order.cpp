// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "displayorder.h"
#include <string>
#include <vector>

int
main()
{
    struct Item {
        std::string label;
        int saved;
    };
    const std::vector<Item> original = { { "Kodak", 0 }, { "eastman", 8 }, { "Fuji", 3 }, { "EASTMAN", 12 } };
    const auto display = DisplayOrder::sorted(original, [](const Item& i) { return i.label; });
    const int expected[] = { 8, 12, 3, 0 };
    for (int i = 0; i < 4; ++i)
        if (display[i].saved != expected[i])
            return 1;
    return original[0].saved == 0 && original[1].saved == 8 ? 0 : 1;
}
