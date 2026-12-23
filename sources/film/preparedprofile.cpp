// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "preparedprofile.h"
#include <algorithm>
#include <cmath>

bool
PreparedCurveLookup::build(const SampledCurve& source, std::size_t bins)
{
    *this = {};

    if (!source.valid_knots() || bins < 2 || bins > 1048576)
        return false;

    native_ = source;
    scale_ = static_cast<double>(bins) / (static_cast<double>(source.x.back()) - source.x.front());
    bins_.reserve(bins);

    for (std::size_t i = 0; i < bins; ++i) {
        const double position = source.x.front() + static_cast<double>(i) / scale_;
        const auto upper = std::lower_bound(source.x.begin(), source.x.end(), position);

        bins_.push_back(static_cast<std::uint32_t>(upper - source.x.begin()));
    }

    return true;
}

float
PreparedCurveLookup::sample_clamped(float position) const
{
    if (!valid())
        return 0;

    if (position <= native_.x.front())
        return native_.y.front();

    if (position >= native_.x.back())
        return native_.y.back();

    if (!std::isfinite(position))
        return native_.sample(position);

    const auto bin = std::min(bins_.size() - 1,
                              static_cast<std::size_t>((static_cast<double>(position) - native_.x.front()) * scale_));

    std::size_t upper = bins_[bin];
    // These local corrections also handle bins straddling a native kink and
    // rounding at a bin boundary, while preserving lower_bound semantics.
    while (upper && native_.x[upper - 1] >= position)
        --upper;

    while (upper < native_.x.size() && native_.x[upper] < position)
        ++upper;

    if (!upper)
        return native_.y.front();

    if (upper == native_.x.size())
        return native_.y.back();

    const float x0 = native_.x[upper - 1], x1 = native_.x[upper];
    const float y0 = native_.y[upper - 1], y1 = native_.y[upper];

    if (std::abs(x1 - x0) < 1e-12f)
        return y0;

    const float t = (position - x0) / (x1 - x0);

    return y0 + t * (y1 - y0);
}

std::size_t
PreparedCurveLookup::bytes() const
{
    return (native_.x.size() + native_.y.size()) * sizeof(float) + bins_.size() * sizeof(std::uint32_t);
}

bool
PreparedExposureTable::build(float minimum, float maximum, float step, const std::function<Row(float)>& evaluate,
                             bool print_stage)
{
    *this = {};

    if (!std::isfinite(minimum) || !std::isfinite(maximum) || !std::isfinite(step) || step <= 0
        || minimum + step <= minimum || maximum < minimum || (maximum - minimum) / step > 100000)
        return false;

    step_ = step;
    print_stage_ = print_stage;

    for (float wavelength = minimum; wavelength <= maximum + .001f; wavelength += step) {
        const auto row = evaluate(wavelength);

        for (float value : row)
            if (!std::isfinite(value)) {
                *this = {};

                return false;
            }

        positions_.push_back(wavelength);
        rows_.push_back(row);
    }

    return valid();
}

FilmExposure
PreparedExposureTable::expose(const SampledCurve& spectrum) const
{
    FilmExposure result;

    if (!valid() || !spectrum.valid())
        return result;

    const auto first = std::lower_bound(positions_.begin(), positions_.end(), spectrum.x.front());
    const auto offset = static_cast<std::size_t>(first - positions_.begin());
    const bool indexed = offset + spectrum.x.size() <= positions_.size()
                         && std::equal(spectrum.x.begin(), spectrum.x.end(), positions_.begin() + offset);

    for (std::size_t i = 0; i < positions_.size(); ++i) {
        float input = 0;

        if (!indexed)
            input = spectrum.sample(positions_[i], 0.0f);
        else if (i >= offset && i - offset < spectrum.y.size()) {
            const auto j = i - offset;
            // Preserve SampledCurve's arithmetic even at an exact knot.
            if (!j)
                input = spectrum.y.front();
            else {
                const float dx = spectrum.x[j] - spectrum.x[j - 1];
                const float t = std::abs(dx) < 1e-12f ? 0.0f : (positions_[i] - spectrum.x[j - 1]) / dx;

                input = spectrum.y[j - 1] + t * (spectrum.y[j] - spectrum.y[j - 1]);
            }
        }

        const float power = print_stage_ ? rows_[i][0] * std::max(0.0f, input) : input;

        result.red += power * rows_[i][1] * step_;
        result.green += power * rows_[i][2] * step_;
        result.blue += power * rows_[i][3] * step_;
    }

    return result;
}

std::size_t
PreparedExposureTable::bytes() const
{
    return positions_.size() * sizeof(float) + rows_.size() * sizeof(Row);
}
