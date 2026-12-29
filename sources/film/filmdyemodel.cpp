// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "filmdyemodel.h"
#include "runtimeprofiles.h"
#include "statusmdensitometer.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <vector>

namespace {

float
log_sensitivity_to_linear(float value)
{
    return std::pow(10.0f, value);
}

struct SensitivityWindow {
    float center_nm = 0.0f;
    float sigma_nm = 1.0f;
    bool valid = false;
};

SensitivityWindow
measure_sensitivity_window(const SampledCurve& log_curve)
{
    SensitivityWindow result;

    if (!log_curve.valid()) {
        return result;
    }

    double weight_sum = 0.0;
    double weighted_x = 0.0;

    for (std::size_t i = 0; i < log_curve.x.size(); ++i) {
        const double weight = static_cast<double>(log_sensitivity_to_linear(log_curve.y[i]));

        weight_sum += weight;
        weighted_x += weight * static_cast<double>(log_curve.x[i]);
    }

    if (weight_sum <= 0.0) {
        return result;
    }

    const double center = weighted_x / weight_sum;

    double variance_sum = 0.0;

    for (std::size_t i = 0; i < log_curve.x.size(); ++i) {
        const double weight = static_cast<double>(log_sensitivity_to_linear(log_curve.y[i]));

        const double dx = static_cast<double>(log_curve.x[i]) - center;

        variance_sum += weight * dx * dx;
    }

    const double sigma = std::sqrt(variance_sum / weight_sum);

    if (!std::isfinite(center) || !std::isfinite(sigma) || sigma <= 1e-6) {
        return result;
    }

    result.center_nm = static_cast<float>(center);

    result.sigma_nm = static_cast<float>(sigma);

    result.valid = true;

    return result;
}

// Priors describe wavelength response, not the digitizer's knot density.
// Retain the complete measured support, including points outside the rendering
// interval, but sample on its wavelength lattice without extrapolation.
SampledCurve
sensitivity_on_lattice(const SampledCurve& curve, float origin, float step)
{
    SampledCurve result;

    if (!curve.valid_knots() || !std::isfinite(step) || step <= 0)
        return result;

    const double first = std::ceil((static_cast<double>(curve.x.front()) - origin) / step);
    const double last = std::floor((static_cast<double>(curve.x.back()) - origin) / step);

    if (last < first || last - first > 100000)
        return result;

    for (double i = first; i <= last; ++i) {
        const float wavelength = static_cast<float>(origin + i * step);

        result.x.push_back(wavelength);
        result.y.push_back(curve.sample(wavelength));
    }

    return result;
}

float
sensitivity_window_weight(const SensitivityWindow& window, float wavelength_nm)
{
    if (!window.valid) {
        return 0.0f;
    }

    const float z = (wavelength_nm - window.center_nm) / window.sigma_nm;

    return std::exp(-0.5f * z * z);
}

float
peak_wavelength(const SampledCurve& curve)
{
    if (!curve.valid()) {
        return 0.0f;
    }

    std::size_t peak_index = 0;

    for (std::size_t i = 1; i < curve.y.size(); ++i) {
        if (curve.y[i] > curve.y[peak_index]) {
            peak_index = i;
        }
    }

    return curve.x[peak_index];
}

float
integrated_area(const SampledCurve& curve)
{
    if (!curve.valid() || curve.x.size() < 2) {
        return 0.0f;
    }

    double area = 0.0;

    for (std::size_t i = 1; i < curve.x.size(); ++i) {
        const double dx = static_cast<double>(curve.x[i] - curve.x[i - 1]);

        const double y0 = std::max(0.0, static_cast<double>(curve.y[i - 1]));

        const double y1 = std::max(0.0, static_cast<double>(curve.y[i]));

        area += 0.5 * (y0 + y1) * dx;
    }

    return static_cast<float>(area);
}

bool
basic_partition_valid(const SampledCurve& neutral_increment, const SampledCurve& cyan, const SampledCurve& magenta,
                      const SampledCurve& yellow, const SampledCurve& reconstructed_increment,
                      const SampledCurve& reconstructed_midscale, const SampledCurve& residual)
{
    return neutral_increment.valid() && cyan.valid() && magenta.valid() && yellow.valid()
           && reconstructed_increment.valid() && reconstructed_midscale.valid() && residual.valid();
}

}  // namespace

bool
FilmDyeModel::load_profile(const std::string& resources, const std::string& identifier, const FilmStock& stock,
                           float wavelength_min_nm, float wavelength_max_nm, float wavelength_step_nm,
                           float calibration_log_exposure)
{
    try {
        CompactProfileAdapter::Data data;
        std::string error;

        return CompactProfileAdapter::prepare(RuntimeProfiles::negative(resources, identifier),
                                              CompactProfileAdapter::Stage::Negative, wavelength_min_nm,
                                              wavelength_max_nm, wavelength_step_nm, data, error)
               && estimate_from_curves(data.minimum_density, data.midscale_density, stock, wavelength_min_nm,
                                       wavelength_max_nm, wavelength_step_nm, calibration_log_exposure);
    } catch (const std::exception&) {
        return false;
    }
}

bool
FilmDyeModel::valid() const
{
    return minimum_density_.valid() && midscale_neutral_density_.valid()
           && basic_partition_valid(neutral_increment_, cyan_contribution_, magenta_contribution_, yellow_contribution_,
                                    reconstructed_increment_, reconstructed_midscale_, residual_)
           && cyan_basis_per_record_density_.valid() && magenta_basis_per_record_density_.valid()
           && yellow_basis_per_record_density_.valid() && calibrated_reconstructed_midscale_.valid()
           && calibration_residual_.valid() && calibrated_;
}

bool
FilmDyeModel::estimate_from_curves(const SampledCurve& minimum, const SampledCurve& midscale, const FilmStock& stock,
                                   float wavelength_min_nm, float wavelength_max_nm, float wavelength_step_nm,
                                   float calibration_log_exposure, bool align_basis_grid,
                                   bool uniform_sensitivity_prior)
{
    const SampledCurve minimum_copy = minimum, midscale_copy = midscale;

    *this = FilmDyeModel();

    if (!minimum_copy.valid_knots() || !midscale_copy.valid_knots())
        return false;

    minimum_density_ = minimum_copy;
    midscale_neutral_density_ = midscale_copy;

    return estimate_from_stock(stock, wavelength_min_nm, wavelength_max_nm, wavelength_step_nm, align_basis_grid,
                               uniform_sensitivity_prior)
           && calibrate_to_characteristic(stock, calibration_log_exposure);
}

bool
FilmDyeModel::calibrated() const
{
    return calibrated_;
}

bool
FilmDyeModel::initialize_total_density_basis(const FilmSpectralDyeDensity& dyes, float minimum, float maximum,
                                             float step)
{
    *this = FilmDyeModel();

    if (!(step > 0) || maximum <= minimum)
        return false;

    const SampledCurve* native[] = { &dyes.cyan_density, &dyes.magenta_density, &dyes.yellow_density };

    float low = minimum, high = maximum;

    for (const auto* curve : native) {
        if (!curve->valid_knots())
            return false;

        low = std::max(low, curve->x.front());
        high = std::min(high, curve->x.back());
    }

    low = minimum + std::ceil((low - minimum) / step) * step;

    if (high - low < step)
        return false;

    SampledCurve* basis[] = { &cyan_basis_per_record_density_, &magenta_basis_per_record_density_,
                              &yellow_basis_per_record_density_ };

    for (std::size_t i = 0; low + i * step <= high + .001f; ++i) {
        const float wavelength = low + i * step;
        float sum = 0;

        for (int c = 0; c < 3; ++c) {
            const float value = native[c]->sample(wavelength);

            if (!std::isfinite(value))
                return false;

            basis[c]->x.push_back(wavelength);
            basis[c]->y.push_back(value);
            sum += value;
        }
        // Computational additive origin only: never a measured D-min spectrum.
        minimum_density_.x.push_back(wavelength);
        minimum_density_.y.push_back(0);
        midscale_neutral_density_.x.push_back(wavelength);
        midscale_neutral_density_.y.push_back(std::max(0.0f, sum));
    }

    neutral_increment_ = reconstructed_increment_ = reconstructed_midscale_ = calibrated_reconstructed_midscale_
        = midscale_neutral_density_;

    cyan_contribution_ = *basis[0];
    magenta_contribution_ = *basis[1];
    yellow_contribution_ = *basis[2];
    residual_ = calibration_residual_ = minimum_density_;
    diagnostics_.calibration_record_density = diagnostics_.calibration_record_increment = { 1, 1, 1 };
    diagnostics_.sample_count = minimum_density_.x.size();
    calibrated_ = total_density_basis_ = true;

    return valid();
}

const SampledCurve&
FilmDyeModel::minimum_density() const
{
    return minimum_density_;
}

const SampledCurve&
FilmDyeModel::midscale_neutral_density() const
{
    return midscale_neutral_density_;
}

const SampledCurve&
FilmDyeModel::neutral_increment() const
{
    return neutral_increment_;
}

const SampledCurve&
FilmDyeModel::cyan_contribution() const
{
    return cyan_contribution_;
}

const SampledCurve&
FilmDyeModel::magenta_contribution() const
{
    return magenta_contribution_;
}

const SampledCurve&
FilmDyeModel::yellow_contribution() const
{
    return yellow_contribution_;
}

const SampledCurve&
FilmDyeModel::cyan_basis_per_record_density() const
{
    return cyan_basis_per_record_density_;
}

const SampledCurve&
FilmDyeModel::magenta_basis_per_record_density() const
{
    return magenta_basis_per_record_density_;
}

const SampledCurve&
FilmDyeModel::yellow_basis_per_record_density() const
{
    return yellow_basis_per_record_density_;
}

const SampledCurve&
FilmDyeModel::reconstructed_increment() const
{
    return reconstructed_increment_;
}

const SampledCurve&
FilmDyeModel::reconstructed_midscale() const
{
    return reconstructed_midscale_;
}

const SampledCurve&
FilmDyeModel::residual() const
{
    return residual_;
}

const SampledCurve&
FilmDyeModel::calibrated_reconstructed_midscale() const
{
    return calibrated_reconstructed_midscale_;
}

const SampledCurve&
FilmDyeModel::calibration_residual() const
{
    return calibration_residual_;
}

const FilmDyeModel::Diagnostics&
FilmDyeModel::diagnostics() const
{
    return diagnostics_;
}

bool
FilmDyeModel::estimate_from_stock(const FilmStock& stock, float wavelength_min_nm, float wavelength_max_nm,
                                  float wavelength_step_nm, bool align_basis_grid, bool uniform_sensitivity_prior)
{
    if (!stock.valid() || wavelength_step_nm <= 0.0f || wavelength_max_nm < wavelength_min_nm) {
        return false;
    }

    float start_nm = std::max(wavelength_min_nm,
                              std::max(minimum_density_.x.front(), midscale_neutral_density_.x.front()));

    const double first_index = std::ceil((static_cast<double>(start_nm) - wavelength_min_nm) / wavelength_step_nm);

    if (align_basis_grid)
        start_nm = static_cast<float>(wavelength_min_nm + first_index * wavelength_step_nm);

    const float end_nm = std::min(wavelength_max_nm,
                                  std::min(minimum_density_.x.back(), midscale_neutral_density_.x.back()));

    const auto& sensitivity = stock.sensitivity();

    const auto window = [&](const SampledCurve& curve) {
        return measure_sensitivity_window(
            uniform_sensitivity_prior ? sensitivity_on_lattice(curve, wavelength_min_nm, wavelength_step_nm) : curve);
    };

    const SensitivityWindow cyan_window = window(sensitivity.red_sensitive_log);
    const SensitivityWindow magenta_window = window(sensitivity.green_sensitive_log);
    const SensitivityWindow yellow_window = window(sensitivity.blue_sensitive_log);

    if (!cyan_window.valid || !magenta_window.valid || !yellow_window.valid) {
        return false;
    }

    diagnostics_.cyan_prior_center_nm = cyan_window.center_nm;
    diagnostics_.magenta_prior_center_nm = magenta_window.center_nm;
    diagnostics_.yellow_prior_center_nm = yellow_window.center_nm;

    diagnostics_.cyan_prior_sigma_nm = cyan_window.sigma_nm;
    diagnostics_.magenta_prior_sigma_nm = magenta_window.sigma_nm;
    diagnostics_.yellow_prior_sigma_nm = yellow_window.sigma_nm;

    double squared_error_sum = 0.0;
    float max_abs_error = 0.0f;
    float max_error_wavelength_nm = 0.0f;
    std::size_t count = 0;

    std::size_t grid_index = 0;

    for (float wavelength_nm = start_nm; wavelength_nm <= end_nm + 0.001f;
         wavelength_nm = align_basis_grid
                             ? static_cast<float>(wavelength_min_nm + (first_index + ++grid_index) * wavelength_step_nm)
                             : wavelength_nm + wavelength_step_nm) {
        const float dmin = minimum_density_.sample(wavelength_nm, 0.0f);

        const float dmid = midscale_neutral_density_.sample(wavelength_nm, 0.0f);

        const float increment = std::max(0.0f, dmid - dmin);

        const float cyan_weight_raw = sensitivity_window_weight(cyan_window, wavelength_nm);

        const float magenta_weight_raw = sensitivity_window_weight(magenta_window, wavelength_nm);

        const float yellow_weight_raw = sensitivity_window_weight(yellow_window, wavelength_nm);

        const float weight_sum = cyan_weight_raw + magenta_weight_raw + yellow_weight_raw;

        if (weight_sum <= 1e-20f) {
            return false;
        }

        const float cyan = increment * cyan_weight_raw / weight_sum;

        const float magenta = increment * magenta_weight_raw / weight_sum;

        const float yellow = increment * yellow_weight_raw / weight_sum;

        const float reconstructed_increment = cyan + magenta + yellow;

        const float reconstructed_midscale = dmin + reconstructed_increment;

        const float error = reconstructed_midscale - dmid;

        neutral_increment_.x.push_back(wavelength_nm);
        neutral_increment_.y.push_back(increment);

        cyan_contribution_.x.push_back(wavelength_nm);
        cyan_contribution_.y.push_back(cyan);

        magenta_contribution_.x.push_back(wavelength_nm);
        magenta_contribution_.y.push_back(magenta);

        yellow_contribution_.x.push_back(wavelength_nm);
        yellow_contribution_.y.push_back(yellow);

        reconstructed_increment_.x.push_back(wavelength_nm);
        reconstructed_increment_.y.push_back(reconstructed_increment);

        reconstructed_midscale_.x.push_back(wavelength_nm);
        reconstructed_midscale_.y.push_back(reconstructed_midscale);

        residual_.x.push_back(wavelength_nm);
        residual_.y.push_back(error);

        squared_error_sum += static_cast<double>(error) * static_cast<double>(error);

        const float abs_error = std::abs(error);

        if (abs_error > max_abs_error) {
            max_abs_error = abs_error;
            max_error_wavelength_nm = wavelength_nm;
        }

        ++count;
    }

    if (count == 0
        || !basic_partition_valid(neutral_increment_, cyan_contribution_, magenta_contribution_, yellow_contribution_,
                                  reconstructed_increment_, reconstructed_midscale_, residual_)) {
        return false;
    }

    diagnostics_.sample_count = count;
    diagnostics_.rms_reconstruction_error = static_cast<float>(
        std::sqrt(squared_error_sum / static_cast<double>(count)));

    diagnostics_.max_abs_reconstruction_error = max_abs_error;

    diagnostics_.max_error_wavelength_nm = max_error_wavelength_nm;

    diagnostics_.cyan_peak_wavelength_nm = peak_wavelength(cyan_contribution_);

    diagnostics_.magenta_peak_wavelength_nm = peak_wavelength(magenta_contribution_);

    diagnostics_.yellow_peak_wavelength_nm = peak_wavelength(yellow_contribution_);

    const float cyan_area = integrated_area(cyan_contribution_);

    const float magenta_area = integrated_area(magenta_contribution_);

    const float yellow_area = integrated_area(yellow_contribution_);

    const float total_area = cyan_area + magenta_area + yellow_area;

    if (total_area > 1e-20f) {
        diagnostics_.cyan_integrated_fraction = cyan_area / total_area;

        diagnostics_.magenta_integrated_fraction = magenta_area / total_area;

        diagnostics_.yellow_integrated_fraction = yellow_area / total_area;
    }

    return true;
}

bool
FilmDyeModel::calibrate_to_characteristic(const FilmStock& stock, float calibration_log_exposure)
{
    if (!basic_partition_valid(neutral_increment_, cyan_contribution_, magenta_contribution_, yellow_contribution_,
                               reconstructed_increment_, reconstructed_midscale_, residual_)) {
        return false;
    }

    const auto& curves = stock.characteristic();

    diagnostics_.calibration_log_exposure = calibration_log_exposure;

    diagnostics_.minimum_record_density.red = curves.red_density.y.front();
    diagnostics_.minimum_record_density.green = curves.green_density.y.front();
    diagnostics_.minimum_record_density.blue = curves.blue_density.y.front();

    // The basis is scaled at the state the measured midscale-neutral spectrum represents: its own
    // ISO Status M densities, on the 5 nm grid where both gross references are published. Middle
    // grey (calibration_log_exposure) is an exposure placement and need not reach that density.
    SampledCurve neutral;

    for (float wavelength = 380.0f; wavelength <= 700.001f; wavelength += 5.0f)
        if (wavelength >= minimum_density_.x.front() && wavelength <= minimum_density_.x.back()
            && wavelength >= midscale_neutral_density_.x.front() && wavelength <= midscale_neutral_density_.x.back()) {
            neutral.x.push_back(wavelength);
            neutral.y.push_back(midscale_neutral_density_.sample(wavelength, 0.0f));
        }

    const auto status_m = StatusMDensitometer().measure(neutral);

    diagnostics_.calibration_record_density.red = static_cast<float>(status_m[0]);
    diagnostics_.calibration_record_density.green = static_cast<float>(status_m[1]);
    diagnostics_.calibration_record_density.blue = static_cast<float>(status_m[2]);

    diagnostics_.calibration_record_increment.red = diagnostics_.calibration_record_density.red
                                                    - diagnostics_.minimum_record_density.red;

    diagnostics_.calibration_record_increment.green = diagnostics_.calibration_record_density.green
                                                      - diagnostics_.minimum_record_density.green;

    diagnostics_.calibration_record_increment.blue = diagnostics_.calibration_record_density.blue
                                                     - diagnostics_.minimum_record_density.blue;

    const FilmDensity& reference_increment = diagnostics_.calibration_record_increment;

    if (reference_increment.red <= 1e-8f || reference_increment.green <= 1e-8f || reference_increment.blue <= 1e-8f) {
        std::cerr << "error: dye basis calibration reference density increment "
                     "is not positive in all three records"
                  << std::endl;

        return false;
    }

    double squared_error_sum = 0.0;
    float max_abs_error = 0.0f;
    float max_error_wavelength_nm = 0.0f;
    std::size_t count = 0;

    for (std::size_t i = 0; i < neutral_increment_.x.size(); ++i) {
        const float wavelength_nm = neutral_increment_.x[i];

        const float cyan_basis = cyan_contribution_.y[i] / reference_increment.red;

        const float magenta_basis = magenta_contribution_.y[i] / reference_increment.green;

        const float yellow_basis = yellow_contribution_.y[i] / reference_increment.blue;

        cyan_basis_per_record_density_.x.push_back(wavelength_nm);
        cyan_basis_per_record_density_.y.push_back(cyan_basis);

        magenta_basis_per_record_density_.x.push_back(wavelength_nm);
        magenta_basis_per_record_density_.y.push_back(magenta_basis);

        yellow_basis_per_record_density_.x.push_back(wavelength_nm);
        yellow_basis_per_record_density_.y.push_back(yellow_basis);

        const float dmin = minimum_density_.sample(wavelength_nm, 0.0f);

        const float reconstructed = dmin + reference_increment.red * cyan_basis
                                    + reference_increment.green * magenta_basis
                                    + reference_increment.blue * yellow_basis;

        const float measured = midscale_neutral_density_.sample(wavelength_nm, 0.0f);

        const float error = reconstructed - measured;

        calibrated_reconstructed_midscale_.x.push_back(wavelength_nm);
        calibrated_reconstructed_midscale_.y.push_back(reconstructed);

        calibration_residual_.x.push_back(wavelength_nm);
        calibration_residual_.y.push_back(error);

        squared_error_sum += static_cast<double>(error) * static_cast<double>(error);

        const float abs_error = std::abs(error);

        if (abs_error > max_abs_error) {
            max_abs_error = abs_error;
            max_error_wavelength_nm = wavelength_nm;
        }

        ++count;
    }

    if (count == 0 || !cyan_basis_per_record_density_.valid() || !magenta_basis_per_record_density_.valid()
        || !yellow_basis_per_record_density_.valid() || !calibrated_reconstructed_midscale_.valid()
        || !calibration_residual_.valid()) {
        return false;
    }

    diagnostics_.calibration_rms_error = static_cast<float>(std::sqrt(squared_error_sum / static_cast<double>(count)));

    diagnostics_.calibration_max_abs_error = max_abs_error;

    diagnostics_.calibration_max_error_wavelength_nm = max_error_wavelength_nm;

    calibrated_ = true;

    return true;
}

SampledCurve
FilmDyeModel::synthesize_density(const FilmDensity& spectral_coordinate) const
{
    SampledCurve result;

    if (!calibrated_) {
        return result;
    }

    const FilmDensity& minimum_record = diagnostics_.minimum_record_density;

    const float red_increment = std::max(0.0f, spectral_coordinate.red - minimum_record.red);

    const float green_increment = std::max(0.0f, spectral_coordinate.green - minimum_record.green);

    const float blue_increment = std::max(0.0f, spectral_coordinate.blue - minimum_record.blue);

    for (std::size_t i = 0; i < cyan_basis_per_record_density_.x.size(); ++i) {
        const float wavelength_nm = cyan_basis_per_record_density_.x[i];

        const float dmin = minimum_on_basis_.empty() ? minimum_density_.sample(wavelength_nm, 0.0f)
                                                     : minimum_on_basis_[i];

        const float total_density = dmin + red_increment * cyan_basis_per_record_density_.y[i]
                                    + green_increment * magenta_basis_per_record_density_.y[i]
                                    + blue_increment * yellow_basis_per_record_density_.y[i];

        result.x.push_back(wavelength_nm);

        result.y.push_back(std::max(0.0f, total_density));
    }

    return result;
}

void
FilmDyeModel::prepare_runtime_tables(bool enabled)
{
    minimum_on_basis_.clear();

    if (enabled && calibrated_)
        for (float wavelength : cyan_basis_per_record_density_.x)
            minimum_on_basis_.push_back(minimum_density_.sample(wavelength, 0.0f));
}

SampledCurve
FilmDyeModel::synthesize_transmittance(const FilmDensity& spectral_coordinate) const
{
    const SampledCurve spectral_density = synthesize_density(spectral_coordinate);

    SampledCurve result;

    if (!spectral_density.valid()) {
        return result;
    }

    result.x = spectral_density.x;
    result.y.reserve(spectral_density.y.size());

    for (float density_value : spectral_density.y) {
        result.y.push_back(std::pow(10.0f, -density_value));
    }

    return result;
}

FilmDensity
FilmDyeModel::neutral_record_density(const FilmStock& stock, float log_exposure) const
{
    const auto& curves = stock.characteristic();

    FilmDensity result;

    result.red = sample_characteristic_clamped(curves.red_density, log_exposure);

    result.green = sample_characteristic_clamped(curves.green_density, log_exposure);

    result.blue = sample_characteristic_clamped(curves.blue_density, log_exposure);

    return result;
}

SampledCurve
FilmDyeModel::synthesize_neutral_density(const FilmStock& stock, float log_exposure) const
{
    return synthesize_density(neutral_record_density(stock, log_exposure));
}

SampledCurve
FilmDyeModel::synthesize_neutral_transmittance(const FilmStock& stock, float log_exposure) const
{
    return synthesize_transmittance(neutral_record_density(stock, log_exposure));
}

float
FilmDyeModel::sample_characteristic_clamped(const SampledCurve& curve, float log_exposure)
{
    if (!curve.valid()) {
        return 0.0f;
    }

    if (log_exposure <= curve.x.front()) {
        return curve.y.front();
    }

    if (log_exposure >= curve.x.back()) {
        return curve.y.back();
    }

    return curve.sample(log_exposure, curve.y.front());
}
