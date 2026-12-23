// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "filmdensitycalibration.h"

#include "filmdyemodel.h"

#include <algorithm>
#include <cmath>

FilmDensityCalibration::FilmDensityCalibration(const FilmDyeModel& model, const FilmDensity& zero_target,
                                               const SampledCurve& minimum_spectral_density)
    : FilmDensityCalibration(model, zero_target, minimum_spectral_density, Settings())
{}

FilmDensityCalibration::FilmDensityCalibration(const FilmDyeModel& model, const FilmDensity& zero_target,
                                               const SampledCurve& minimum_spectral_density, const Settings& settings)
    : model_(model)
    , settings_(settings)
    , zero_target_(to_vec3(zero_target))
    , minimum_status_m_(densitometer_.measure(minimum_spectral_density))
{
    lower_bound_ = to_vec3(model_.diagnostics().minimum_record_density);

    const auto& c = model_.cyan_basis_per_record_density();
    const auto& m = model_.magenta_basis_per_record_density();
    const auto& y = model_.yellow_basis_per_record_density();

    if (!model_.valid() || c.x != m.x || c.x != y.x || settings_.iterations <= 0 || settings_.maximum_update <= 0
        || settings_.convergence_tolerance <= 0 || settings_.gradient_tolerance <= 0
        || settings_.line_search_steps <= 0)
        return;

    if (!finite(lower_bound_) || !finite(zero_target_))
        return;

    for (int j = 0; j < 3; ++j)
        if (zero_target_[j] < lower_bound_[j])
            return;
    // A total-density surrogate has a mathematical zero-amount origin, not a
    // measured stock anchor. Measuring that zero gives an absolute inverse.
    if (model_.total_density_basis())
        zero_target_ = { { 0, 0, 0 } };

    for (std::size_t i = 0; i < c.x.size(); ++i) {
        const double minimum = model_.minimum_density().sample(c.x[i]);

        if (!std::isfinite(minimum) || minimum < 0)
            return;

        minimum_density_.push_back(minimum);
        basis_.push_back({ c.y[i], m.y[i], y.y[i] });

        Vec3 weights;

        for (int channel = 0; channel < 3; ++channel) {
            weights[channel] = StatusMDensitometer::weight(channel, c.x[i]);
            product_sums_[channel] += weights[channel];

            if (!std::isfinite(basis_.back()[channel]) || (basis_.back()[channel] < 0 && !model_.total_density_basis()))
                return;
        }

        products_.push_back(weights);
    }

    if (settings_.prepared_weights)
        densitometer_.prepare_grid(c.x);

    Mat3 unused;

    if (!evaluate_bounded(lower_bound_, minimum_status_m_, unused)
        || !evaluate_bounded(zero_target_, zero_measured_, zero_jacobian_))
        return;

    Vec3 probe;

    valid_ = solve_3x3(zero_jacobian_, { { 1, 0, 0 } }, probe);

    return;
}

bool
FilmDensityCalibration::valid() const
{
    return valid_;
}

FilmDensityCalibration::Result
FilmDensityCalibration::solve(const FilmDensity& target) const
{
    return solve_bounded(target);
}

// The constrained model is linear in spectral optical density. Differentiating
// -log10(sum(w * 10^-D) / sum(w)) gives a transmitted-power weighted mean of
// each dye basis. No finite differences or float casts enter the iteration.
bool
FilmDensityCalibration::evaluate_bounded(const Vec3& input, Vec3& measured, Mat3& jacobian) const
{
    Vec3 numerator = {};

    jacobian = {};

    for (std::size_t i = 0; i < basis_.size(); ++i) {
        double density = minimum_density_[i];

        for (int j = 0; j < 3; ++j)
            density += (input[j] - lower_bound_[j]) * basis_[i][j];

        const bool active = density >= 0;
        const double transmission = std::pow(10.0, -std::max(0.0, density));

        for (int channel = 0; channel < 3; ++channel) {
            const double power = products_[i][channel] * transmission;

            numerator[channel] += power;

            for (int j = 0; j < 3; ++j)
                jacobian[channel][j] += active ? power * basis_[i][j] : 0;
        }
    }

    for (int channel = 0; channel < 3; ++channel) {
        if (!(numerator[channel] > 0) || !(product_sums_[channel] > 0))
            return false;

        measured[channel] = -std::log10(numerator[channel] / product_sums_[channel]);

        for (int j = 0; j < 3; ++j)
            jacobian[channel][j] /= numerator[channel];
    }

    return finite(measured);
}

FilmDensityCalibration::Result
FilmDensityCalibration::solve_bounded(const FilmDensity& target_status_m) const
{
    Result result;
    const auto target = to_vec3(target_status_m);

    if (!valid_ || !finite(target))
        return result;

    Vec3 desired = add(zero_measured_, subtract(target, zero_target_));

    for (int j = 0; j < 3; ++j) {
        if (desired[j] < minimum_status_m_[j]) {
            desired[j] = minimum_status_m_[j];
            result.floor_projected = true;
        }
    }

    result.desired_status_m = desired;

    Vec3 delta;

    if (!solve_3x3(zero_jacobian_, subtract(desired, zero_measured_), delta))
        return result;

    Vec3 input = add(zero_target_, delta);

    for (int j = 0; j < 3; ++j)
        input[j] = std::max(lower_bound_[j], input[j]);

    for (int iteration = 0; iteration < settings_.iterations; ++iteration) {
        result.iterations = iteration + 1;

        Vec3 measured;
        Mat3 jacobian;

        if (!evaluate_bounded(input, measured, jacobian))
            return result;

        const Vec3 residual = subtract(desired, measured);
        Mat3 normal = {};
        Vec3 rhs = {};

        for (int j = 0; j < 3; ++j)
            for (int c = 0; c < 3; ++c) {
                rhs[j] += jacobian[c][j] * residual[c];

                for (int k = 0; k < 3; ++k)
                    normal[j][k] += jacobian[c][j] * jacobian[c][k];
            }

        Vec3 projected_gradient = rhs;

        for (int j = 0; j < 3; ++j)
            if (input[j] == lower_bound_[j] && rhs[j] < 0)
                projected_gradient[j] = 0;

        if (max_abs(projected_gradient) <= settings_.gradient_tolerance) {
            result.stationary = true;
            break;
        }

        for (int j = 0; j < 3; ++j)
            normal[j][j] += settings_.levenberg_marquardt_lambda;

        Vec3 update = {};
        double best = 0;
        // Only three variables: enumerate the eight active sets of the local
        // constrained quadratic. Bound variables land exactly on their floor.
        for (int free = 0; free < 8; ++free) {
            Mat3 system = normal;
            Vec3 right = rhs, step;

            for (int j = 0; j < 3; ++j)
                if (!(free & (1 << j))) {
                    const double fixed = lower_bound_[j] - input[j];

                    for (int k = 0; k < 3; ++k)
                        if (free & (1 << k))
                            right[k] -= normal[k][j] * fixed;

                    for (int k = 0; k < 3; ++k)
                        system[j][k] = system[k][j] = 0;

                    system[j][j] = 1;
                    right[j] = fixed;
                }

            if (!solve_3x3(system, right, step))
                continue;

            bool feasible = true;

            for (int j = 0; j < 3; ++j)
                if ((free & (1 << j)) && input[j] + step[j] < lower_bound_[j])
                    feasible = false;

            if (!feasible)
                continue;

            double cost = 0;

            for (int j = 0; j < 3; ++j) {
                cost -= rhs[j] * step[j];

                for (int k = 0; k < 3; ++k)
                    cost += .5 * step[j] * normal[j][k] * step[k];
            }

            if (cost < best) {
                best = cost;
                update = step;
            }
        }

        if (!(best < 0))
            break;

        double scale = std::min(1.0, settings_.maximum_update / std::max(1e-30, max_abs(update)));
        bool accepted = false;

        for (int line = 0; line < settings_.line_search_steps; ++line) {
            Vec3 candidate = input;

            for (int j = 0; j < 3; ++j)
                candidate[j] = std::max(lower_bound_[j], input[j] + scale * update[j]);

            Vec3 candidate_measured;
            Mat3 unused;

            if (evaluate_bounded(candidate, candidate_measured, unused)
                && rms(subtract(desired, candidate_measured)) < rms(residual)) {
                input = candidate;
                accepted = true;
                break;
            }

            scale *= .5;
        }

        if (!accepted)
            break;
    }

    Vec3 final_measured;
    Mat3 final_jacobian;

    if (!evaluate_bounded(input, final_measured, final_jacobian))
        return result;

    for (int j = 0; j < 3; ++j) {
        double gradient = 0;

        for (int c = 0; c < 3; ++c)
            gradient += final_jacobian[c][j] * (desired[c] - final_measured[c]);

        result.projected_gradient[j] = (input[j] == lower_bound_[j] && gradient < 0) ? 0 : gradient;
    }

    result.stationary = max_abs(result.projected_gradient) <= settings_.gradient_tolerance;
    result.calibrated_density = to_density(input);
    // Report closure of the actual public FP32 spectrum, rather than only the
    // smooth double evaluation used by the optimizer.
    result.measured_status_m = densitometer_.measure(model_.synthesize_density(result.calibrated_density));
    result.residual = subtract(desired, result.measured_status_m);
    result.valid = finite(result.residual);
    result.converged = result.valid && max_abs(result.residual) <= settings_.convergence_tolerance;

    return result;
}

bool
FilmDensityCalibration::calibrate(const FilmDensity& target_status_m, FilmDensity& calibrated_density) const
{
    const Result result = solve(target_status_m);

    if (!result.valid) {
        return false;
    }

    calibrated_density = result.calibrated_density;

    return true;
}

const FilmDensityCalibration::Vec3&
FilmDensityCalibration::zero_target() const
{
    return zero_target_;
}

const FilmDensityCalibration::Vec3&
FilmDensityCalibration::zero_measured() const
{
    return zero_measured_;
}

const FilmDensityCalibration::Vec3&
FilmDensityCalibration::minimum_status_m() const
{
    return minimum_status_m_;
}

const std::array<std::array<double, 3>, 3>&
FilmDensityCalibration::zero_jacobian() const
{
    return zero_jacobian_;
}

const FilmDensityCalibration::Settings&
FilmDensityCalibration::settings() const
{
    return settings_;
}

FilmDensityCalibration::Vec3
FilmDensityCalibration::minimum_coordinates() const
{
    return to_vec3(model_.diagnostics().minimum_record_density);
}

FilmDensityCalibration::Vec3
FilmDensityCalibration::to_vec3(const FilmDensity& density)
{
    return { { static_cast<double>(density.red), static_cast<double>(density.green),
               static_cast<double>(density.blue) } };
}

FilmDensity
FilmDensityCalibration::to_density(const Vec3& value)
{
    FilmDensity result;

    result.red = static_cast<float>(value[0]);

    result.green = static_cast<float>(value[1]);

    result.blue = static_cast<float>(value[2]);

    return result;
}

bool
FilmDensityCalibration::finite(const Vec3& value)
{
    return std::isfinite(value[0]) && std::isfinite(value[1]) && std::isfinite(value[2]);
}

FilmDensityCalibration::Vec3
FilmDensityCalibration::add(const Vec3& a, const Vec3& b)
{
    return { { a[0] + b[0], a[1] + b[1], a[2] + b[2] } };
}

FilmDensityCalibration::Vec3
FilmDensityCalibration::subtract(const Vec3& a, const Vec3& b)
{
    return { { a[0] - b[0], a[1] - b[1], a[2] - b[2] } };
}

double
FilmDensityCalibration::rms(const Vec3& value)
{
    return std::sqrt((value[0] * value[0] + value[1] * value[1] + value[2] * value[2]) / 3.0);
}

double
FilmDensityCalibration::max_abs(const Vec3& value)
{
    return std::max(std::abs(value[0]), std::max(std::abs(value[1]), std::abs(value[2])));
}

bool
FilmDensityCalibration::solve_3x3(Mat3 matrix, Vec3 rhs, Vec3& solution)
{
    for (int column = 0; column < 3; ++column) {
        int pivot = column;

        for (int row = column + 1; row < 3; ++row) {
            if (std::abs(matrix[row][column]) > std::abs(matrix[pivot][column])) {
                pivot = row;
            }
        }

        if (std::abs(matrix[pivot][column]) < 1e-12) {
            return false;
        }

        if (pivot != column) {
            std::swap(matrix[pivot], matrix[column]);

            std::swap(rhs[pivot], rhs[column]);
        }

        const double divisor = matrix[column][column];

        for (int j = column; j < 3; ++j) {
            matrix[column][j] /= divisor;
        }

        rhs[column] /= divisor;

        for (int row = 0; row < 3; ++row) {
            if (row == column) {
                continue;
            }

            const double factor = matrix[row][column];

            for (int j = column; j < 3; ++j) {
                matrix[row][j] -= factor * matrix[column][j];
            }

            rhs[row] -= factor * rhs[column];
        }
    }

    solution = rhs;

    return true;
}
