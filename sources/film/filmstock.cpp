// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "filmstock.h"
#include "runtimeprofiles.h"

#include <cctype>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <vector>

namespace {


CurveValidationResult
validate_curve(const std::string& name, const SampledCurve& curve, float tolerance)
{
    CurveValidationResult result;

    result.name = name;
    result.sample_count = curve.x.size();

    if (!curve.valid()) {
        result.passed = false;
        result.max_abs_error = std::numeric_limits<float>::infinity();

        return result;
    }

    for (std::size_t i = 0; i < curve.x.size(); ++i) {
        const float sampled = curve.sample(curve.x[i], std::numeric_limits<float>::quiet_NaN());

        const float error = std::abs(sampled - curve.y[i]);

        if (error > result.max_abs_error) {
            result.max_abs_error = error;
            result.worst_index = i;
            result.x = curve.x[i];
            result.expected = curve.y[i];
            result.sampled = sampled;
        }
    }

    result.passed = std::isfinite(result.max_abs_error) && result.max_abs_error <= tolerance;

    return result;
}


}  // namespace

FilmStock::FilmStock(const std::string& name)
    : name_(name)
{}

bool
FilmStock::load_profile(const std::string& resources, const std::string& identifier)
{
    try {
        CompactProfileAdapter::Data data;
        std::string error;

        return CompactProfileAdapter::prepare(RuntimeProfiles::negative(resources, identifier),
                                              CompactProfileAdapter::Stage::Negative, 380, 700, 5, data, error)
               && initialize(data.sensitivity, data.characteristic);
    } catch (const std::exception&) {
        return false;
    }
}

bool
FilmStock::valid() const
{
    return sensitivity_.blue_sensitive_log.valid() && sensitivity_.green_sensitive_log.valid()
           && sensitivity_.red_sensitive_log.valid() && characteristic_.blue_density.valid()
           && characteristic_.green_density.valid() && characteristic_.red_density.valid();
}

bool
FilmStock::initialize(const FilmSpectralSensitivity& sensitivity, const FilmCharacteristicCurves& characteristic)
{
    if (!sensitivity.red_sensitive_log.valid_knots() || !sensitivity.green_sensitive_log.valid_knots()
        || !sensitivity.blue_sensitive_log.valid_knots() || !characteristic.red_density.valid_knots()
        || !characteristic.green_density.valid_knots() || !characteristic.blue_density.valid_knots()) {
        sensitivity_ = {};
        characteristic_ = {};

        return false;
    }

    sensitivity_ = sensitivity;
    characteristic_ = characteristic;

    return valid();
}

const std::string&
FilmStock::name() const
{
    return name_;
}

const FilmSpectralSensitivity&
FilmStock::sensitivity() const
{
    return sensitivity_;
}

const FilmCharacteristicCurves&
FilmStock::characteristic() const
{
    return characteristic_;
}


std::vector<CurveValidationResult>
FilmStock::validate_interpolation(float tolerance) const
{
    std::vector<CurveValidationResult> results;

    results.push_back(validate_curve("red spectral sensitivity", sensitivity_.red_sensitive_log, tolerance));

    results.push_back(validate_curve("green spectral sensitivity", sensitivity_.green_sensitive_log, tolerance));

    results.push_back(validate_curve("blue spectral sensitivity", sensitivity_.blue_sensitive_log, tolerance));

    results.push_back(validate_curve("red characteristic", characteristic_.red_density, tolerance));

    results.push_back(validate_curve("green characteristic", characteristic_.green_density, tolerance));

    results.push_back(validate_curve("blue characteristic", characteristic_.blue_density, tolerance));

    return results;
}
