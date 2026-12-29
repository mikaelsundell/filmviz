// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "printfilmstock.h"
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

    if (curve.empty())
        return result;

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

PrintFilmStock::PrintFilmStock(const std::string& name)
    : name_(name)
{}

bool
PrintFilmStock::load_profile(const std::string& resources, const std::string& identifier)
{
    try {
        CompactProfileAdapter::Data data;
        std::string error;

        if (!CompactProfileAdapter::prepare(RuntimeProfiles::print(resources, identifier),
                                            CompactProfileAdapter::Stage::Print, 380, 700, 5, data, error)
            || data.monochrome)
            return false;

        SpectralSensitivity s;

        s.cyan_forming_log = data.sensitivity.red_sensitive_log;
        s.magenta_forming_log = data.sensitivity.green_sensitive_log;
        s.yellow_forming_log = data.sensitivity.blue_sensitive_log;

        if (!initialize_render_data(s,
                                    { data.characteristic.red_density, data.characteristic.green_density,
                                      data.characteristic.blue_density },
                                    data.print_dye, data.print_status_a_coordinates))
            return false;

        mtf_ = { data.mtf[0], data.mtf[1], data.mtf[2] };

        for (auto* curve : { &mtf_.red_response_percent, &mtf_.green_response_percent, &mtf_.blue_response_percent })
            for (float& value : curve->y)
                value *= 100.0f;

        granularity_ = { data.grain.density[0], data.grain.density[1], data.grain.density[2],
                         data.grain.sigma[0],   data.grain.sigma[1],   data.grain.sigma[2] };

        return true;
    } catch (const std::exception&) {
        return false;
    }
}

bool
PrintFilmStock::valid() const
{
    if (render_data_only_) {
        return sensitivity_.yellow_forming_log.valid_knots() && sensitivity_.magenta_forming_log.valid_knots()
               && sensitivity_.cyan_forming_log.valid_knots() && characteristic_.red_density.valid_knots()
               && characteristic_.green_density.valid_knots() && characteristic_.blue_density.valid_knots()
               && dye_density_.visual_neutral_density.valid_knots() && dye_density_.cyan_density.valid_knots()
               && dye_density_.magenta_density.valid_knots() && dye_density_.yellow_density.valid_knots();
    }

    return sensitivity_.yellow_forming_log.valid() && sensitivity_.magenta_forming_log.valid()
           && sensitivity_.cyan_forming_log.valid() && sensitivity_.auxiliary_trace_a_log.valid()
           && sensitivity_.auxiliary_trace_b_log.valid()

           && characteristic_.red_density.valid() && characteristic_.green_density.valid()
           && characteristic_.blue_density.valid()

           && dye_density_.visual_neutral_density.valid() && dye_density_.cyan_density.valid()
           && dye_density_.magenta_density.valid() && dye_density_.yellow_density.valid()

           && mtf_.red_response_percent.valid() && mtf_.green_response_percent.valid()
           && mtf_.blue_response_percent.valid()

           && granularity_.red_density.valid() && granularity_.green_density.valid()
           && granularity_.blue_density.valid() && granularity_.red_rms.valid() && granularity_.green_rms.valid()
           && granularity_.blue_rms.valid();
}

bool
PrintFilmStock::initialize_render_data(const SpectralSensitivity& sensitivity,
                                       const CharacteristicCurves& characteristic,
                                       const SpectralDyeDensity& dye_density, bool native_status_a_coordinates)
{
    native_status_a_coordinates_ = native_status_a_coordinates;
    sensitivity_ = sensitivity;
    characteristic_ = characteristic;
    dye_density_ = dye_density;
    mtf_ = {};
    granularity_ = {};
    render_data_only_ = true;

    if (valid())
        return true;

    sensitivity_ = {};
    characteristic_ = {};
    dye_density_ = {};

    return false;
}

const std::string&
PrintFilmStock::name() const
{
    return name_;
}

const PrintFilmStock::SpectralSensitivity&
PrintFilmStock::sensitivity() const
{
    return sensitivity_;
}

const PrintFilmStock::CharacteristicCurves&
PrintFilmStock::characteristic() const
{
    return characteristic_;
}

const PrintFilmStock::SpectralDyeDensity&
PrintFilmStock::dye_density() const
{
    return dye_density_;
}

const PrintFilmStock::ModulationTransferFunction&
PrintFilmStock::mtf() const
{
    return mtf_;
}

const PrintFilmStock::DiffuseRMSGranularity&
PrintFilmStock::granularity() const
{
    return granularity_;
}

std::vector<CurveValidationResult>
PrintFilmStock::validate_interpolation(float tolerance) const
{
    std::vector<CurveValidationResult> results;

    results.push_back(
        validate_curve(name_ + " yellow-forming spectral sensitivity", sensitivity_.yellow_forming_log, tolerance));

    results.push_back(
        validate_curve(name_ + " magenta-forming spectral sensitivity", sensitivity_.magenta_forming_log, tolerance));

    results.push_back(
        validate_curve(name_ + " cyan-forming spectral sensitivity", sensitivity_.cyan_forming_log, tolerance));

    results.push_back(
        validate_curve(name_ + " spectral sensitivity auxiliary A", sensitivity_.auxiliary_trace_a_log, tolerance));

    results.push_back(
        validate_curve(name_ + " spectral sensitivity auxiliary B", sensitivity_.auxiliary_trace_b_log, tolerance));

    results.push_back(validate_curve(name_ + " red sensitometric", characteristic_.red_density, tolerance));

    results.push_back(validate_curve(name_ + " green sensitometric", characteristic_.green_density, tolerance));

    results.push_back(validate_curve(name_ + " blue sensitometric", characteristic_.blue_density, tolerance));

    results.push_back(
        validate_curve(name_ + " visual-neutral spectral dye density", dye_density_.visual_neutral_density, tolerance));

    results.push_back(validate_curve(name_ + " cyan spectral dye density", dye_density_.cyan_density, tolerance));

    results.push_back(validate_curve(name_ + " magenta spectral dye density", dye_density_.magenta_density, tolerance));

    results.push_back(validate_curve(name_ + " yellow spectral dye density", dye_density_.yellow_density, tolerance));

    results.push_back(validate_curve(name_ + " red MTF", mtf_.red_response_percent, tolerance));

    results.push_back(validate_curve(name_ + " green MTF", mtf_.green_response_percent, tolerance));

    results.push_back(validate_curve(name_ + " blue MTF", mtf_.blue_response_percent, tolerance));

    results.push_back(validate_curve(name_ + " red granularity density", granularity_.red_density, tolerance));

    results.push_back(validate_curve(name_ + " green granularity density", granularity_.green_density, tolerance));

    results.push_back(validate_curve(name_ + " blue granularity density", granularity_.blue_density, tolerance));

    results.push_back(validate_curve(name_ + " red diffuse RMS granularity", granularity_.red_rms, tolerance));

    results.push_back(validate_curve(name_ + " green diffuse RMS granularity", granularity_.green_rms, tolerance));

    results.push_back(validate_curve(name_ + " blue diffuse RMS granularity", granularity_.blue_rms, tolerance));

    return results;
}
