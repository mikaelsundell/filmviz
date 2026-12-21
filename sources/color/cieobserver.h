// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file cieobserver.h
 * @brief Loads and samples CIE colour-matching functions.
 */

#include "filmdata.h"

#include <string>

/**
 * @class CIEObserver
 * @brief Loads and samples CIE colour-matching functions.
 */
class CIEObserver {
public:
    /**
     * @brief Creates an empty instance to be populated before use.
     */
    CIEObserver() = default;

    /**
     * @brief Constructs the CIEObserver instance from the supplied configuration.
     */
    explicit CIEObserver(const std::string& filename);

    /**
     * @brief Loads CIE colour-matching curves from the specified table file.
     */
    bool load(const std::string& filename);

    /**
     * @brief Clears the observer curves and their filename.
     */
    void clear();

    /**
     * @brief Reports whether all three colour-matching curves contain matching samples.
     */
    bool valid() const;

    /**
     * @brief Returns the loaded observer table filename.
     */
    const std::string& filename() const;

    /**
     * @brief Returns the sampled CIE x-bar colour-matching function.
     */
    const SampledCurve& xbar() const;

    /**
     * @brief Returns the sampled CIE y-bar colour-matching function.
     */
    const SampledCurve& ybar() const;

    /**
     * @brief Returns the sampled CIE z-bar colour-matching function.
     */
    const SampledCurve& zbar() const;

private:
    SampledCurve xbar_;
    SampledCurve ybar_;
    SampledCurve zbar_;
    std::string filename_;
};
