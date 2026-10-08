// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell.

#pragma once

#include "filmdata.h"

#include <string>

class MonochromePrintModel {
public:
    bool load(const std::string& characteristic_filename, float middle_gray);
    float density(float negative_density, float reference_negative_density,
                  float printer_light_blue, float printer_light_master,
                  float flash_percent) const;
    float viewed_signal(float print_density) const;
    const SampledCurve& characteristic() const { return characteristic_; }
    float minimum_density() const { return minimum_density_; }
    float reference_log_exposure() const { return reference_log_exposure_; }

private:
    SampledCurve characteristic_;
    float minimum_density_ = 0.0f;
    float reference_log_exposure_ = 0.0f;
};
