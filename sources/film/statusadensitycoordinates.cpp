// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "statusadensitycoordinates.h"
#include <algorithm>
#include <cmath>
#include <limits>

// ISO 5/3-1984 Table 3. Measurement weights, not stock calibration.
double
StatusADensityCoordinates::weight(int channel, double wavelength)
{
    static const std::vector<double> r = { 2.568, 4.638, 5,     4.871, 4.604, 4.286, 3.900, 3.551,
                                           3.165, 2.776, 2.383, 1.970, 1.551, 1.141, .741,  .341 };
    static const std::vector<double> g = { 1.650, 3.822, 4.782, 5, 4.906, 4.644, 4.221, 3.609, 2.766, 1.579 };
    static const std::vector<double> b = { 3.602, 4.819, 5, 4.912, 4.620, 4.040, 2.989, 1.566, .165 };
    const auto& values = channel == 0 ? r : channel == 1 ? g : b;
    const double low = channel == 0 ? 600 : channel == 1 ? 500 : 420;
    const double high = low + 10 * (values.size() - 1);
    const double left = channel == 0 ? .270 : channel == 1 ? .220 : .380;
    const double right = channel == 0 ? -.040 : channel == 1 ? -.170 : -.140;
    double log;

    if (wavelength <= low)
        log = values.front() + left * (wavelength - low);
    else if (wavelength >= high)
        log = values.back() + right * (wavelength - high);
    else {
        const double x = (wavelength - low) / 10;
        const auto i = std::size_t(x);
        log = values[i] + (x - i) * (values[i + 1] - values[i]);
    }

    return std::pow(10.0, log - 5);
}

bool
StatusADensityCoordinates::initialize(const FilmSpectralDyeDensity& source)
{
    basis_.clear();
    weights_.clear();
    zero_jacobian_ = {};

    const auto& c = source.cyan_density;
    const auto& m = source.magenta_density;
    const auto& y = source.yellow_density;

    if (!c.valid_knots() || !m.valid_knots() || !y.valid_knots())
        return false;

    minimum_ = std::max({ c.x.front(), m.x.front(), y.x.front() });
    maximum_ = std::min({ c.x.back(), m.x.back(), y.x.back() });

    if (!(maximum_ > minimum_))
        return false;
    // Split at every native PL density breakpoint and ISO log-product knot.
    // Four-point Gauss integration preserves the native model; no uniform-grid
    // smoothing or hidden source resampling enters the coordinate conversion.
    std::vector<double> edges = { minimum_, maximum_ };

    for (const auto* curve : { &c, &m, &y })
        for (double x : curve->x)
            if (x > minimum_ && x < maximum_)
                edges.push_back(x);

    for (int x = 420; x <= 750; x += 10)
        if (x > minimum_ && x < maximum_)
            edges.push_back(x);

    std::sort(edges.begin(), edges.end());
    edges.erase(std::unique(edges.begin(), edges.end()), edges.end());

    const auto sample = [](const SampledCurve& curve, double x) {
        const auto upper = std::lower_bound(curve.x.begin(), curve.x.end(), x);

        if (upper == curve.x.begin())
            return double(curve.y.front());
        if (upper == curve.x.end())
            return double(curve.y.back());

        const auto i = std::size_t(upper - curve.x.begin());

        return curve.y[i - 1]
               + (x - curve.x[i - 1]) * (double(curve.y[i]) - curve.y[i - 1]) / (double(curve.x[i]) - curve.x[i - 1]);
    };

    static constexpr double nodes[] = { -.8611363115940526, -.3399810435848563, .3399810435848563, .8611363115940526 };

    static constexpr double gauss[] = { .3478548451374539, .6521451548625461, .6521451548625461, .3478548451374539 };

    Vec3 sums = {};

    for (std::size_t interval = 1; interval < edges.size(); ++interval) {
        const double lo = edges[interval - 1], hi = edges[interval];

        for (int n = 0; n < 4; ++n) {
            const double x = (lo + hi) / 2 + nodes[n] * (hi - lo) / 2;

            basis_.push_back({ sample(c, x), sample(m, x), sample(y, x) });

            Vec3 weights;

            for (int j = 0; j < 3; ++j) {
                weights[j] = weight(j, x) * gauss[n] * (hi - lo) / 2;
                sums[j] += weights[j];
            }

            weights_.push_back(weights);
        }
    }

    for (auto& row : weights_)
        for (int j = 0; j < 3; ++j)
            row[j] /= sums[j];

    Vec3 unused;

    return evaluate({}, unused, zero_jacobian_);
}

bool
StatusADensityCoordinates::measure_spectrum(const SampledCurve& spectrum, double minimum, double maximum,
                                            Vec3& measured)
{
    if (!spectrum.valid_knots() || !(maximum > minimum) || minimum < spectrum.x.front() || maximum > spectrum.x.back())
        return false;

    std::vector<double> edges { minimum, maximum };

    for (double x : spectrum.x)
        if (x > minimum && x < maximum)
            edges.push_back(x);
    for (int x = 420; x <= 750; x += 10)
        if (x > minimum && x < maximum)
            edges.push_back(x);

    std::sort(edges.begin(), edges.end());
    edges.erase(std::unique(edges.begin(), edges.end()), edges.end());

    const auto sample = [&](double x) {
        const auto upper = std::lower_bound(spectrum.x.begin(), spectrum.x.end(), x);

        if (upper == spectrum.x.begin())
            return double(spectrum.y.front());
        if (upper == spectrum.x.end())
            return double(spectrum.y.back());

        const auto i = std::size_t(upper - spectrum.x.begin());

        return spectrum.y[i - 1]
               + (x - spectrum.x[i - 1]) * (double(spectrum.y[i]) - spectrum.y[i - 1])
                     / (double(spectrum.x[i]) - spectrum.x[i - 1]);
    };

    const auto integral = [](double a, double b, double width) {
        const double t = (b - a) * std::log(10.0);

        return width * std::pow(10.0, a) * (std::abs(t) > 1e-12 ? std::expm1(t) / t : 1.0);
    };

    for (int ch = 0; ch < 3; ++ch) {
        double numerator = 0, denominator = 0;

        for (std::size_t i = 1; i < edges.size(); ++i) {
            const double a = edges[i - 1], b = edges[i], u = std::log10(weight(ch, a)), v = std::log10(weight(ch, b));

            denominator += integral(u, v, b - a);
            numerator += integral(u - sample(a), v - sample(b), b - a);
        }

        if (!(numerator > 0 && denominator > 0))
            return false;

        measured[ch] = -std::log10(numerator / denominator);

        if (!std::isfinite(measured[ch]))
            return false;
    }

    return true;
}

bool
StatusADensityCoordinates::evaluate(const Vec3& amounts, Vec3& measured, Mat3& jacobian) const
{
    if (basis_.empty())
        return false;

    Vec3 numerator = {};
    jacobian = {};

    for (std::size_t i = 0; i < basis_.size(); ++i) {
        double density = 0;
        for (int j = 0; j < 3; ++j)
            density += basis_[i][j] * amounts[j];
        const double transmission = std::pow(10.0, -std::max(0.0, density));

        for (int ch = 0; ch < 3; ++ch) {
            const double power = weights_[i][ch] * transmission;
            numerator[ch] += power;

            if (density >= 0)
                for (int j = 0; j < 3; ++j)
                    jacobian[ch][j] += power * basis_[i][j];
        }
    }

    for (int ch = 0; ch < 3; ++ch) {
        if (!(numerator[ch] > 0))
            return false;

        measured[ch] = -std::log10(numerator[ch]);

        for (int j = 0; j < 3; ++j)
            jacobian[ch][j] /= numerator[ch];
    }

    return true;
}

double
StatusADensityCoordinates::max_abs(const Vec3& v)
{
    return std::max({ std::abs(v[0]), std::abs(v[1]), std::abs(v[2]) });
}

double
StatusADensityCoordinates::rms(const Vec3& v)
{
    return std::sqrt((v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) / 3);
}

StatusADensityCoordinates::Result
StatusADensityCoordinates::solve(const FilmDensity& target) const
{
    Result result;
    const Vec3 desired = { target.red, target.green, target.blue };

    for (double v : desired)
        if (!std::isfinite(v))
            return result;

    Vec3 input;

    if (!solve_3x3(zero_jacobian_, desired, input))
        return result;
    for (auto& v : input)
        v = std::max(0.0, v);
    for (int iteration = 0; iteration < 64; ++iteration) {
        result.iterations = iteration + 1;
        Vec3 measured;
        Mat3 jacobian;

        if (!evaluate(input, measured, jacobian))
            return result;

        Vec3 residual;
        for (int j = 0; j < 3; ++j)
            residual[j] = desired[j] - measured[j];
        Mat3 normal = {};
        Vec3 rhs = {};

        for (int j = 0; j < 3; ++j)
            for (int c = 0; c < 3; ++c) {
                rhs[j] += jacobian[c][j] * residual[c];

                for (int k = 0; k < 3; ++k)
                    normal[j][k] += jacobian[c][j] * jacobian[c][k];
            }

        Vec3 projected = rhs;

        for (int j = 0; j < 3; ++j)
            if (input[j] == 0 && rhs[j] < 0)
                projected[j] = 0;
        if (max_abs(projected) <= 1e-8 || max_abs(residual) <= 1e-8)
            break;
        for (int j = 0; j < 3; ++j)
            normal[j][j] += 1e-5;

        Vec3 update = {};
        double best = 0;

        for (int free = 0; free < 8; ++free) {
            Mat3 system = normal;
            Vec3 right = rhs, step;

            for (int j = 0; j < 3; ++j)
                if (!(free & (1 << j))) {
                    const double fixed = -input[j];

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
                if ((free & (1 << j)) && input[j] + step[j] < 0)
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

        double scale = std::min(1.0, .5 / std::max(1e-30, max_abs(update)));
        bool accepted = false;

        for (int line = 0; line < 8; ++line) {
            Vec3 candidate = input;
            for (int j = 0; j < 3; ++j)
                candidate[j] = std::max(0.0, input[j] + scale * update[j]);
            Vec3 measured;
            Mat3 unused;

            if (evaluate(candidate, measured, unused)) {
                Vec3 error;
                for (int j = 0; j < 3; ++j)
                    error[j] = desired[j] - measured[j];
                // Near a constrained stationary point, an O(epsilon) change
                // in the objective cannot order the candidates reliably.
                // Resolve that tie by a strictly improving projected gradient,
                // retaining the original closure/stationarity criteria.
                long double before = 0, after = 0;
                double predicted_descent = 0;

                Vec3 candidate_gradient = {};

                for (int j = 0; j < 3; ++j) {
                    before += static_cast<long double>(residual[j]) * residual[j];
                    after += static_cast<long double>(error[j]) * error[j];
                    predicted_descent += rhs[j] * (candidate[j] - input[j]);

                    for (int ch = 0; ch < 3; ++ch)
                        candidate_gradient[j] += unused[ch][j] * error[ch];
                    if (candidate[j] == 0 && candidate_gradient[j] < 0)
                        candidate_gradient[j] = 0;
                }

                const long double rounding = 64 * std::numeric_limits<double>::epsilon() * std::max(1.0L, before);
                const bool refined = after <= before + rounding && predicted_descent >= 0
                                     && predicted_descent <= rounding
                                     && max_abs(candidate_gradient) < max_abs(projected);

                if (after < before || refined) {
                    input = candidate;
                    accepted = true;
                    break;
                }
            }

            scale *= .5;
        }

        if (!accepted)
            break;
    }

    Mat3 jacobian;
    if (!evaluate(input, result.measured, jacobian))
        return result;
    Vec3 gradient = {};

    for (int j = 0; j < 3; ++j) {
        result.residual[j] = result.measured[j] - desired[j];

        for (int c = 0; c < 3; ++c)
            gradient[j] += jacobian[c][j] * (desired[c] - result.measured[c]);
        if (input[j] == 0 && gradient[j] < 0)
            gradient[j] = 0;
    }

    result.projected_gradient = gradient;
    result.stationary = max_abs(gradient) <= 1e-8;
    result.amounts = { float(input[0]), float(input[1]), float(input[2]) };
    // Report the public FP32 coordinates, not only the optimizer's doubles.
    if (!evaluate({ result.amounts.red, result.amounts.green, result.amounts.blue }, result.measured, jacobian))
        return Result();
    for (int j = 0; j < 3; ++j)
        result.residual[j] = result.measured[j] - desired[j];

    result.converged = max_abs(result.residual) <= 1e-6;
    result.valid = result.stationary || result.converged;

    return result;
}

std::vector<float>
StatusADensityCoordinates::packed() const
{
    std::vector<float> data;

    for (const auto& row : zero_jacobian_) {
        for (double x : row)
            data.push_back(float(x));
        data.push_back(0);
    }

    for (std::size_t i = 0; i < basis_.size(); ++i) {
        for (double x : basis_[i])
            data.push_back(float(x));
        data.push_back(0);
        for (double x : weights_[i])
            data.push_back(float(x));
        data.push_back(0);
    }

    return data;
}

bool
StatusADensityCoordinates::solve_3x3(Mat3 matrix, Vec3 rhs, Vec3& solution)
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
