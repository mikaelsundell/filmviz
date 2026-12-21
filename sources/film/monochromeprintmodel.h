// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file monochromeprintmodel.h
 * @brief Develops and views a single-record monochrome print approximation.
 */

#include "filmdata.h"

#include <string>

/**
 * @class MonochromePrintModel
 * @brief Develops and views a single-record monochrome print approximation.
 */
class MonochromePrintModel {
public:
    /**
     * @brief Initializes the print characteristic and relative viewing reference.
     */
    bool initialize(const SampledCurve& characteristic, float middle_gray);

    /**
     * @brief Develops negative density with the configured printer timing and flash.
     */
    float density(float negative_density, float reference_negative_density, float printer_light_blue,
                  float printer_light_master, float flash_percent) const;

    /**
     * @brief Converts print density to the model's positive viewing signal.
     */
    float viewed_signal(float print_density) const;

    /**
     * @brief Returns the single-record print characteristic curve.
     */
    const SampledCurve& characteristic() const { return characteristic_; }

    /**
     * @brief Develops negative density with the configured printer timing and flash.
     */
    float minimum_density() const { return minimum_density_; }

    /**
     * @brief Returns the relative log-exposure reference used by the print approximation.
     */
    float reference_log_exposure() const { return reference_log_exposure_; }

private:
    SampledCurve characteristic_;
    float minimum_density_ = 0.0f;
    float reference_log_exposure_ = 0.0f;
};
