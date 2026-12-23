// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "colorreversalmodel.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <set>

bool
ColorReversalModel::initialize(const FilmSpectralDyeDensity& source, float minimum, float maximum, float step)
{
    basis_ = source;
    step_ = step;

    if (!(step > 0) || !coordinates_.initialize(source))
        return false;

    minimum_ = minimum + step * std::max(0.0, std::ceil((coordinates_.minimum_wavelength() - minimum) / step));
    maximum_ = std::min(double(maximum),
                        minimum + step * std::floor((coordinates_.maximum_wavelength() - minimum) / step));
    spectral_basis_.clear();

    if (!(maximum_ > minimum_))
        return false;
    for (float x = minimum_; x <= maximum_ + .001f; x += step_)
        spectral_basis_.push_back(
            { basis_.cyan_density.sample(x), basis_.magenta_density.sample(x), basis_.yellow_density.sample(x) });

    return true;
}

SampledCurve
ColorReversalModel::density(const FilmDensity& target, StatusADensityCoordinates::Result& result) const
{
    result = coordinates_.solve(target);

    if (!result.valid)
        return {};

    return synthesize(result.amounts);
}

SampledCurve
ColorReversalModel::synthesize(const FilmDensity& amounts) const
{
    SampledCurve spectrum;
    std::size_t i = 0;

    for (float x = minimum_; x <= maximum_ + .001f; x += step_, ++i) {
        const auto row = prepared_
                             ? spectral_basis_[i]
                             : std::array<float, 3> { basis_.cyan_density.sample(x), basis_.magenta_density.sample(x),
                                                      basis_.yellow_density.sample(x) };

        const double d = double(amounts.red) * row[0] + double(amounts.green) * row[1] + double(amounts.blue) * row[2];

        spectrum.x.push_back(x);
        spectrum.y.push_back(float(std::max(0.0, d)));
    }

    return spectrum;
}


bool
ColorReversalModel::prepare_development(const FilmCharacteristicCurves& source, bool prepared)
{
    prepared_ = prepared;
    growth_ = {};

    const std::array<SampledCurve, 3> curves = { source.red_density, source.green_density, source.blue_density };

    for (const auto& c : curves)
        if (!c.valid_knots())
            return false;

    const float low = std::max({ curves[0].x.front(), curves[1].x.front(), curves[2].x.front() });
    const float high = std::min({ curves[0].x.back(), curves[1].x.back(), curves[2].x.back() });

    if (!(high > low))
        return false;

    std::set<float> points { low, high };
    if (low < 0 && high > 0)
        points.insert(0);

    for (const auto& c : curves)
        for (float x : c.x)
            if (x > low && x < high)
                points.insert(x);

    const auto target = [&](float x) {
        return FilmDensity { curves[0].sample(x), curves[1].sample(x), curves[2].sample(x) };
    };

    const auto exact = [&](float x, FilmDensity& a) {
        const auto r = coordinates_.solve(target(x));
        a = r.amounts;
        return r.valid && r.converged;
    };

    const auto append = [&](float x, const FilmDensity& a) {
        const float v[] = { a.red, a.green, a.blue };
        for (int c = 0; c < 3; ++c) {
            growth_[c].x.push_back(x);
            growth_[c].y.push_back(v[c]);
        }
    };
    // These are derived coordinate curves along the measured common-exposure
    // trajectory, not new measured dye-growth data. Adapt only numerical table
    // resolution to retain the existing 1e-6 density closure criterion.
    std::function<bool(float, FilmDensity, float, FilmDensity, int)> refine;
    refine = [&](float lo, FilmDensity a, float hi, FilmDensity b, int depth) {
        bool split = false;

        for (float t : { .25f, .5f, .75f }) {
            const float x = lo + t * (hi - lo);
            const StatusADensityCoordinates::Vec3 mix = { double(a.red) + t * (double(b.red) - a.red),
                                                          double(a.green) + t * (double(b.green) - a.green),
                                                          double(a.blue) + t * (double(b.blue) - a.blue) };
            StatusADensityCoordinates::Vec3 measured;
            StatusADensityCoordinates::Mat3 jacobian;

            if (!coordinates_.evaluate(mix, measured, jacobian))
                return false;

            const auto goal = target(x);

            split |= std::max({ std::abs(measured[0] - goal.red), std::abs(measured[1] - goal.green),
                                std::abs(measured[2] - goal.blue) })
                     > 5e-7;
        }

        if (!split) {
            append(hi, b);
            return true;
        }

        const float mid = (lo + hi) / 2;

        if (depth >= 12 || mid == lo || mid == hi)
            return false;

        FilmDensity m;
        if (!exact(mid, m))
            return false;

        return refine(lo, a, mid, m, depth + 1) && refine(mid, m, hi, b, depth + 1);
    };

    float previous = *points.begin();
    FilmDensity a;
    if (!exact(previous, a))
        return false;
    append(previous, a);

    for (auto i = std::next(points.begin()); i != points.end(); ++i) {
        FilmDensity b;
        if (!exact(*i, b) || !refine(previous, a, *i, b, 0))
            return false;
        previous = *i;
        a = b;
    }

    for (int c = 0; c < 3; ++c)
        if (!growth_tables_[c].build(growth_[c]))
            return false;

    return true;
}

FilmDensity
ColorReversalModel::develop(const FilmLogExposure& e) const
{
    if (!growth_[0].valid_knots())
        return { NAN, NAN, NAN };

    const float x[] = { e.red, e.green, e.blue };
    FilmDensity a;
    float* v[] = { &a.red, &a.green, &a.blue };

    for (int c = 0; c < 3; ++c)
        *v[c] = prepared_ ? growth_tables_[c].sample_clamped(x[c])
                          : growth_[c].sample(std::clamp(x[c], growth_[c].x.front(), growth_[c].x.back()));

    return a;
}

FilmDensity
ColorReversalModel::measure(const FilmDensity& a) const
{
    StatusADensityCoordinates::Vec3 measured;
    StatusADensityCoordinates::Mat3 jacobian;

    if (!coordinates_.evaluate({ a.red, a.green, a.blue }, measured, jacobian))
        return { NAN, NAN, NAN };

    return { float(measured[0]), float(measured[1]), float(measured[2]) };
}
