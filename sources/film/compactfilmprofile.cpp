// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "compactfilmprofile.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <set>
#include <tuple>

namespace {
constexpr std::size_t header_bytes = 64;
constexpr std::size_t descriptor_bytes = 76;
constexpr std::size_t point_bytes = 12;
constexpr std::size_t maximum_file_bytes = 64 * 1024 * 1024;

std::uint32_t
u32(const unsigned char* p)
{
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) | (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}

float
f32(const unsigned char* p)
{
    const std::uint32_t bits = u32(p);
    float value;

    std::memcpy(&value, &bits, sizeof(value));

    return value;
}

double
f64(const unsigned char* p)
{
    const std::uint64_t bits = std::uint64_t(u32(p)) | (std::uint64_t(u32(p + 4)) << 32);
    double value;

    std::memcpy(&value, &bits, sizeof(value));

    return value;
}

bool
hex_digest(const std::string& value)
{
    return value.size() == 64 && value.find_first_not_of("0123456789abcdef") == std::string::npos;
}
}  // namespace

bool
CompactFilmProfile::load(const std::string& filename)
{
    static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559, "IEEE float32 required");
    static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559, "IEEE float64 required");
    *this = CompactFilmProfile();

    const auto fail = [&](const char* message) {
        error_ = message;

        return false;
    };

    std::ifstream file(filename, std::ios::binary | std::ios::ate);

    if (!file)
        return fail("could not open compact profile");

    const auto length = file.tellg();

    if (length < static_cast<std::streamoff>(header_bytes) || length > static_cast<std::streamoff>(maximum_file_bytes))
        return fail("compact profile length outside 64-byte..64-MiB limit");

    std::vector<unsigned char> bytes(static_cast<std::size_t>(length));

    file.seekg(0);

    if (!file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
        return fail("could not read complete compact profile");

    if (std::memcmp(bytes.data(), "FVPROF\0\0", 8) != 0)
        return fail("invalid compact profile magic");

    std::uint32_t h[14];

    for (std::size_t i = 0; i < 14; ++i)
        h[i] = u32(bytes.data() + 8 + 4 * i);
    if (h[0] != 1 || h[1] != header_bytes || h[12] != 0 || h[13] != 0)
        return fail("unsupported compact profile version, flags or header");
    // All arithmetic below is widened before summation; sections must exactly
    // cover the file, with no overlapping spans, padding or unreferenced points.
    const std::uint64_t strings_end = std::uint64_t(h[8]) + h[4];
    const std::uint64_t directory_end = std::uint64_t(h[9]) + std::uint64_t(h[5]) * descriptor_bytes;
    const std::uint64_t points_end = std::uint64_t(h[10]) + std::uint64_t(h[6]) * point_bytes;
    const std::uint64_t metadata_end = std::uint64_t(h[11]) + h[7];

    if (h[2] != bytes.size() || h[8] != header_bytes || strings_end != h[9] || directory_end != h[10]
        || points_end != h[11] || metadata_end != bytes.size() || h[3] < 11 || h[3] > h[4] || h[3] > 1000000
        || h[5] > 100000 || h[7] < 2)
        return fail("invalid compact profile section lengths or counts");

    std::vector<std::string> strings;
    std::size_t cursor = h[8];

    for (std::uint32_t i = 0; i < h[3]; ++i) {
        const auto first = bytes.begin() + cursor;
        const auto end = std::find(first, bytes.begin() + strings_end, 0);

        if (end == bytes.begin() + strings_end)
            return fail("unterminated profile string");

        strings.emplace_back(first, end);
        cursor += strings.back().size() + 1;
    }

    if (cursor != strings_end)
        return fail("invalid profile string count");
    for (std::size_t i = 0; i < 11; ++i) {
        if (strings[i].empty())
            return fail("missing profile identity or provenance");
    }

    if (strings[6] != "3.1.0" || !hex_digest(strings[8]) || !hex_digest(strings[9]))
        return fail("unsupported measurement schema or invalid provenance digest");

    if (strings[5] != "draft" && strings[5] != "source_reviewed" && strings[5] != "legacy_reference")
        return fail("invalid source review status");

    std::vector<Series> decoded;
    std::set<std::tuple<std::string, std::string, std::string>> identities;
    std::uint64_t next_point = 0;
    std::uint64_t decoded_string_bytes = 0;

    for (std::uint32_t i = 0; i < h[5]; ++i) {
        const auto* descriptor = bytes.data() + h[9] + i * descriptor_bytes;
        std::uint32_t d[19];

        for (std::size_t j = 0; j < 19; ++j)
            d[j] = u32(descriptor + 4 * j);
        for (std::size_t j = 0; j < 17; ++j) {
            if (d[j] >= strings.size())
                return fail("profile descriptor string index out of bounds");

            decoded_string_bytes += strings[d[j]].size();
        }

        if (decoded_string_bytes > maximum_file_bytes)
            return fail("decoded curve strings exceed memory limit");

        if (d[17] != next_point || d[18] < 2 || std::uint64_t(d[17]) + d[18] > h[6])
            return fail("invalid curve point span");

        Series s;

        std::string* fields[] = { &s.group_id,    &s.kind,
                                  &s.variant_id,  &s.id,
                                  &s.record,      &s.role,
                                  &s.origin,      &s.x_quantity,
                                  &s.x_unit,      &s.x_scale,
                                  &s.y_quantity,  &s.y_unit,
                                  &s.y_scale,     &s.measurement_system,
                                  &s.reference,   &s.interpolation,
                                  &s.domain_basis };

        for (std::size_t j = 0; j < 17; ++j)
            *fields[j] = strings[d[j]];
        if (s.id.empty() || s.group_id.empty() || s.variant_id.empty()
            || !identities.emplace(s.variant_id, s.group_id, s.id).second)
            return fail("empty or duplicate curve identity");

        if (s.interpolation != "linear_in_stored_coordinates" && s.interpolation != "unspecified")
            return fail("unsupported curve interpolation");

        s.x.reserve(d[18]);
        s.y.reserve(d[18]);

        for (std::uint32_t j = 0; j < d[18]; ++j) {
            const auto* point = bytes.data() + h[10] + (std::uint64_t(d[17]) + j) * point_bytes;
            const double x = f64(point);
            const float y = f32(point + 8);

            if (!std::isfinite(x) || !std::isfinite(y) || (!s.x.empty() && x <= s.x.back()))
                return fail("non-finite sample or non-increasing curve coordinates");

            s.x.push_back(x);
            s.y.push_back(y);
        }

        next_point += d[18];
        decoded.push_back(std::move(s));
    }

    if (next_point != h[6])
        return fail("unreferenced profile points");
    // Metadata is opaque to this numeric reader; the importer validates its
    // JSON contract. It is not used to drive a renderer without semantic review.
    const auto* metadata = reinterpret_cast<const char*>(bytes.data() + h[11]);

    if (metadata[0] != '{' || metadata[h[7] - 1] != '}' || std::memchr(metadata, 0, h[7]) != nullptr)
        return fail("invalid profile metadata envelope");

    for (std::size_t i = 0; i < 11; ++i)
        identity_[i] = std::move(strings[i]);

    metadata_.assign(metadata, h[7]);
    series_ = std::move(decoded);
    file_bytes_ = bytes.size();
    valid_ = true;

    return true;
}

const CompactFilmProfile::Series*
CompactFilmProfile::find(const std::string& variant, const std::string& group, const std::string& series_id) const
{
    for (const auto& s : series_) {
        if (s.variant_id == variant && s.group_id == group && s.id == series_id)
            return &s;
    }

    return nullptr;
}

bool
CompactFilmProfile::Series::sample(double position, float& value) const
{
    if (x.size() < 2 || x.size() != y.size() || !std::isfinite(position) || position < x.front() || position > x.back())
        return false;

    const auto upper = std::lower_bound(x.begin(), x.end(), position);
    const auto index = static_cast<std::size_t>(upper - x.begin());

    if (upper != x.end() && *upper == position) {
        value = y[index];

        return true;
    }

    if (interpolation != "linear_in_stored_coordinates")
        return false;

    const double t = (position - x[index - 1]) / (x[index] - x[index - 1]);

    value = static_cast<float>((1.0 - t) * y[index - 1] + t * y[index]);

    return true;
}

bool
CompactFilmProfile::Series::resample(double minimum, double maximum, double step, Grid& grid) const
{
    grid = {};

    if (!std::isfinite(minimum) || !std::isfinite(maximum) || !std::isfinite(step) || step <= 0.0 || maximum < minimum
        || interpolation != "linear_in_stored_coordinates")
        return false;

    const double intervals = (maximum - minimum) / step;

    if (!std::isfinite(intervals) || intervals > 1000000.0)
        return false;

    const auto count = static_cast<std::size_t>(std::floor(intervals)) + 1;

    for (std::size_t i = 0; i < count; ++i) {
        const double position = minimum + static_cast<double>(i) * step;
        float value = std::numeric_limits<float>::quiet_NaN();
        const bool supported = sample(position, value);

        grid.positions.push_back(position);
        grid.values.push_back(value);
        grid.measured_support.push_back(supported ? 1 : 0);
    }

    return true;
}
