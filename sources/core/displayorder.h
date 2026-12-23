// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file displayorder.h
 * @brief Orders presentation labels without changing persistent catalogue indices.
 */
#include <algorithm>
#include <string>

/**
 * @class DisplayOrder
 * @brief Locale-independent alphabetical order for the inventory's ASCII labels.
 */
class DisplayOrder {
public:
    /** @brief Compares labels case-insensitively; equal folded labels retain stable order. */
    static bool less(const std::string& left, const std::string& right)
    {
        const auto fold = [](unsigned char c) {
            return c >= 'A' && c <= 'Z' ? static_cast<unsigned char>(c + ('a' - 'A')) : c;
        };
        return std::lexicographical_compare(left.begin(), left.end(), right.begin(), right.end(),
                                            [&](unsigned char a, unsigned char b) { return fold(a) < fold(b); });
    }

    /** @brief Returns a sorted copy; identifiers, saved indices and the input remain unchanged. */
    template<class Container, class Label> static Container sorted(Container values, Label label)
    {
        std::stable_sort(values.begin(), values.end(),
                         [&](const auto& a, const auto& b) { return less(label(a), label(b)); });
        return values;
    }
};
