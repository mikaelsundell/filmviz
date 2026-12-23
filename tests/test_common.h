// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file test_common.h
 * @brief Provides deterministic assertion helpers for regression executables.
 */

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>

namespace test {

/**
 * @brief Reports a failed Boolean assertion and returns the condition.
 */
inline bool
check(bool condition, const std::string& message)
{
    if (!condition) {
        std::cerr << "[FAIL] " << message << "\n";
    }

    return condition;
}

/**
 * @brief Checks finite absolute error against the requested tolerance and reports any failure.
 */
inline bool
near(double actual, double expected, double tolerance, const std::string& message)
{
    if (!std::isfinite(actual) || std::abs(actual - expected) > tolerance) {
        std::cerr << "[FAIL] " << message << ": expected " << expected << " +/- " << tolerance << ", got " << actual
                  << "\n";

        return false;
    }

    return true;
}

/**
 * @brief Prints the test result and returns EXIT_SUCCESS or EXIT_FAILURE.
 */
inline int
finish(bool passed, const std::string& name)
{
    if (passed) {
        std::cout << "[PASS] " << name << "\n";
    }

    return passed ? EXIT_SUCCESS : EXIT_FAILURE;
}

}  // namespace test
