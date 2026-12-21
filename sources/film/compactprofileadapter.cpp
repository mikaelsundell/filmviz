// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "compactprofileadapter.h"
#include "compactfilmprofile.h"
#include "statusadensitycoordinates.h"
#include "statusmdensitometer.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <set>
#include <stdexcept>

#include <nlohmann/json.hpp>

namespace {
using Json = nlohmann::json;
using Series = CompactFilmProfile::Series;

class Preparation {
public:
    CompactFilmProfile profile;
    Json metadata;
    const CompactProfileSelection& selection;
    float minimum, maximum, step;
    CompactProfileAdapter::Data data;
    std::set<std::string> reported_groups;

    const Json& meta(const Series& s)
    {
        for (const auto& group : metadata.at("measurement_groups")) {
            if (group.at("id") != s.group_id || group.at("variant") != s.variant_id)
                continue;

            if (group.at("kind") != s.kind)
                throw std::runtime_error("measurement group kind mismatch");

            if (group.at("availability") != "available")
                throw std::runtime_error("selected measurement is not available");

            for (const auto& item : group.at("series")) {
                if (item.at("id") != s.id)
                    continue;

                const auto index = item.at("packed_series_index").get<std::size_t>();

                if (index >= profile.series().size() || &profile.series()[index] != &s || item.at("record") != s.record
                    || item.at("x").at("quantity") != s.x_quantity || item.at("role") != s.role
                    || item.at("origin") != s.origin || item.at("x").at("unit") != s.x_unit
                    || item.at("y").at("quantity") != s.y_quantity || item.at("x").at("coordinate_scale") != s.x_scale
                    || item.at("y").at("coordinate_scale") != s.y_scale || item.at("y").at("unit") != s.y_unit
                    || item.at("y").at("measurement_system") != s.measurement_system
                    || item.at("y").at("reference") != s.reference || item.at("interpolation") != s.interpolation
                    || item.at("domain_basis") != s.domain_basis
                    || item.at("sample_domain").at(0).get<double>() != s.x.front()
                    || item.at("sample_domain").at(1).get<double>() != s.x.back())
                    throw std::runtime_error("metadata and typed curve descriptor disagree");

                if (reported_groups.insert(s.group_id).second) {
                    data.notes.push_back("source group " + s.group_id
                                         + " conditions: " + group.at("conditions").dump());

                    for (const auto& note : group.at("notes"))
                        data.notes.push_back("source group note: " + note.get<std::string>());
                }

                return item;
            }
        }

        throw std::runtime_error("curve metadata association is missing");
    }

    void effects()
    {
        const std::string variant = selection.effects_variant.empty() ? selection.variant : selection.effects_variant;
        const std::string grain_variant = selection.granularity_variant.empty() ? variant
                                                                                : selection.granularity_variant;

        for (int channel = 0; channel < 3; ++channel) {
            const std::string record = data.monochrome ? "monochrome" : channel == 0 ? "R" : channel == 1 ? "G" : "B";
            const Series* density = nullptr;
            const Series* sigma = nullptr;

            for (const auto& s : profile.series()) {
                if (s.record != record)
                    continue;

                if (s.kind == "mtf" && s.variant_id == variant && s.y_quantity == "mtf_percent") {
                    meta(s);

                    if (s.x_unit != "cycles/mm" || s.y_unit != "percent")
                        throw std::runtime_error("unsupported MTF units");

                    data.mtf[channel] = native(s);

                    for (auto& value : data.mtf[channel].y)
                        value *= .01f;
                }

                if (s.kind != "granularity" || s.variant_id != grain_variant)
                    continue;

                if (s.role == "density" && s.y_quantity == "density") {
                    meta(s);
                    density = &s;
                }

                if (s.role == "sigma_d" && s.y_quantity == "sigma_d") {
                    meta(s);
                    sigma = &s;
                }
            }

            if (density && sigma) {
                if (density->x_unit != sigma->x_unit || density->x_quantity != sigma->x_quantity
                    || density->y_unit != "density" || sigma->y_unit != "density")
                    throw std::runtime_error("granularity density/sigma units do not match");

                const float low = float(std::max(density->x.front(), sigma->x.front()));
                const float high = float(std::min(density->x.back(), sigma->x.back()));

                if (!(high > low))
                    throw std::runtime_error("granularity curves have no shared measured support");

                const auto d = native(*density), v = native(*sigma);

                auto& prepared = data.grain.density[channel];
                prepared.x.push_back(float(low));
                prepared.y.push_back(d.sample(float(low)));

                for (std::size_t k = 0; k < d.x.size(); ++k)
                    if (d.x[k] > low && d.x[k] < high) {
                        prepared.x.push_back(d.x[k]);
                        prepared.y.push_back(d.y[k]);
                    }

                prepared.x.push_back(float(high));
                prepared.y.push_back(d.sample(float(high)));
                data.grain.sigma[channel] = v;
            }
        }

        if (!data.grain.density[0].valid()) {
            // A published RMS number is sigma-D * 1000, not a measured curve.
            for (const auto& group : metadata.at("measurement_groups")) {
                if (group.at("kind") != "granularity" || group.at("variant") != grain_variant)
                    continue;

                for (const auto& observation : group.at("observations")) {
                    if (observation.at("quantity") != "rms_granularity"
                        || observation.at("unit") != "rms_granularity_number")
                        continue;

                    const float sigma = observation.at("value").get<float>() * .001f;

                    if (!std::isfinite(sigma) || sigma < 0)
                        throw std::runtime_error("invalid RMS observation");

                    for (int channel = 0; channel < 3; ++channel) {
                        data.grain.density[channel] = { { 0, 4 }, { 0, 4 } };

                        data.grain.sigma[channel] = { { 0, 4 }, { sigma, sigma } };
                    }

                    data.notes.push_back(
                        observation.value("origin", "") == "derived"
                            ? "constant-RMS rendering approximation from explicit project fallback; not a stock-specific measurement: "
                                  + observation.dump()
                            : "constant-RMS rendering approximation from published scalar; not a measured per-density/per-channel curve: "
                                  + observation.dump());
                }
            }
        }

        if (variant != selection.variant || grain_variant != selection.variant)
            data.notes.push_back("renderer reuses source control-condition effects: MTF=" + variant
                                 + ", grain=" + grain_variant + "; not a measurement of selected development variant");
    }

    const Series& one(const std::string& kind, const std::string& variant, const std::string& record,
                      const std::string& role = "", const std::string& reference = "")
    {
        const Series* found = nullptr;

        for (const auto& s : profile.series()) {
            if (s.kind != kind || s.variant_id != variant || s.record != record || (!role.empty() && s.role != role)
                || (kind == "characteristic" && !selection.characteristic_group.empty()
                    && s.group_id != selection.characteristic_group)
                || (!reference.empty() && s.reference != reference))
                continue;

            if (found)
                throw std::runtime_error(
                    "ambiguous " + kind + " record " + record
                    + (kind == "characteristic" ? "; choose characteristic_group" : "; choose a series role"));

            found = &s;
        }

        if (!found)
            throw std::runtime_error("missing " + kind + " record " + record + " in variant " + variant
                                     + (role.empty() ? "" : "; role=" + role)
                                     + (reference.empty() ? "" : "; reference=" + reference));
        meta(*found);

        if (found->interpolation != "linear_in_stored_coordinates")
            throw std::runtime_error("selected curve has no declared interpolation rule");

        return *found;
    }

    SampledCurve native(const Series& s, double scale = 1.0, double offset = 0.0) const
    {
        SampledCurve curve;

        for (std::size_t i = 0; i < s.x.size(); ++i) {
            curve.x.push_back(static_cast<float>(s.x[i] * scale + offset));
            curve.y.push_back(s.y[i]);
        }

        if (!curve.valid_knots())
            throw std::runtime_error("runtime float coordinates collapse or contain invalid knots: " + s.id);

        return curve;
    }

    SampledCurve characteristic(const std::string& record, const std::string& system, const std::string& variant = "")
    {
        const auto& s = one("characteristic", variant.empty() ? selection.variant : variant, record);

        if (s.y_quantity != "density" || s.y_unit != "density" || s.reference != "gross"
            || s.measurement_system != system || s.x_scale != "linear")
            throw std::runtime_error("unsupported characteristic quantity, density system or reference: " + s.id);

        if (!std::isnan(selection.source_log_exposure_per_coordinate)) {
            if (!selection.source_midscale_reference || s.x_quantity != "source_coordinate"
                || s.x_unit != "rotated_source_pdf_point"
                || !std::isfinite(selection.source_log_exposure_per_coordinate)
                || selection.source_log_exposure_per_coordinate <= 0
                || !std::isfinite(selection.source_exposure_coordinate_origin))
                throw std::runtime_error(
                    "source-coordinate interval scale requires own measured-midscale normalization and native PDF coordinates");

            data.notes.push_back(
                "Qualified own-source exposure interval scale; native coordinate origin is arbitrary and removed by own measured-midscale normalization. No absolute logH, EI intercept or manufacturer N asserted.");

            return native(s, selection.source_log_exposure_per_coordinate,
                          -selection.source_log_exposure_per_coordinate * selection.source_exposure_coordinate_origin);
        }

        if (s.x_quantity == "log10_exposure" && s.x_unit == "log10(lux*s)")
            return native(s);
        if (selection.source_midscale_reference)
            throw std::runtime_error("source-midscale reference requires a resolved log-exposure axis");
        if (s.x_quantity != "camera_stops" || s.x_unit != "stops")
            throw std::runtime_error("characteristic needs an independently resolved log exposure axis");

        if (selection.relative_camera_stops) {
            if (meta(s).at("x").contains("mapping") || std::isfinite(selection.stop_zero_log_exposure)
                || std::isfinite(selection.log_exposure_per_stop))
                throw std::runtime_error(
                    "relative stops cannot replace a measured absolute mapping or caller calibration");

            data.notes.push_back(
                "source camera stops -> log10(relative exposure), origin N=0; no absolute lux-second calibration inferred");

            return native(s, std::log10(2.0));
        }

        const auto& x = meta(s).at("x");
        double scale = selection.log_exposure_per_stop, offset = selection.stop_zero_log_exposure;

        if (x.contains("mapping")) {
            const auto& mapping = x.at("mapping");

            if (mapping.at("quantity") != "log10_exposure" || mapping.at("unit") != "log10(lux*s)")
                throw std::runtime_error("unsupported source exposure mapping");

            const auto& ticks = mapping.at("ticks");

            if (ticks.size() < 3)
                throw std::runtime_error("source exposure mapping needs at least three anchors");

            const double a = ticks.front().at("camera_stops"), b = ticks.back().at("camera_stops");

            if (!(b > a))
                throw std::runtime_error("invalid source mapping anchors");

            scale = (ticks.back().at("log10_exposure").get<double>() - ticks.front().at("log10_exposure").get<double>())
                    / (b - a);

            offset = ticks.front().at("log10_exposure").get<double>() - scale * a;

            for (const auto& tick : ticks) {
                if (std::abs(scale * tick.at("camera_stops").get<double>() + offset
                             - tick.at("log10_exposure").get<double>())
                    > 1e-6)
                    throw std::runtime_error("source exposure mapping is not consistently affine");
            }

            if ((!std::isnan(selection.log_exposure_per_stop)
                 && (!std::isfinite(selection.log_exposure_per_stop)
                     || std::abs(selection.log_exposure_per_stop - scale) > 1e-6))
                || (!std::isnan(selection.stop_zero_log_exposure)
                    && (!std::isfinite(selection.stop_zero_log_exposure)
                        || std::abs(selection.stop_zero_log_exposure - offset) > 1e-6)))
                throw std::runtime_error("caller exposure mapping conflicts with source-observed ticks");

            data.notes.push_back("characteristic mapping uses source-observed logE ticks: " + s.id);
        }
        else {
            data.notes.push_back("characteristic mapping uses caller-supplied renderer convention: " + s.id);
        }

        if (!std::isfinite(scale) || !std::isfinite(offset) || scale <= 0)
            throw std::runtime_error("stop-axis characteristic needs explicit mapping; no universal anchor is assumed");

        return native(s, scale, offset);
    }

    void align_midscale_reference()
    {
        if (!selection.source_midscale_reference)
            return;
        if (selection.relative_camera_stops || data.monochrome)
            throw std::runtime_error("midscale reference requires a colour-negative absolute source axis");

        SampledCurve neutral;

        for (float wavelength = minimum; wavelength <= maximum + .001f; wavelength += step) {
            if (wavelength < data.minimum_density.x.front() || wavelength > data.minimum_density.x.back()
                || wavelength < data.midscale_density.x.front() || wavelength > data.midscale_density.x.back())
                continue;
            neutral.x.push_back(wavelength);
            neutral.y.push_back(data.midscale_density.sample(wavelength));
        }

        const auto measured = StatusMDensitometer().measure(neutral);

        SampledCurve* curves[] = { &data.characteristic.red_density, &data.characteristic.green_density,
                                   &data.characteristic.blue_density };

        for (int channel = 0; channel < 3; ++channel) {
            // Every root is measured, not extrapolated. Multiple crossings are ambiguous.
            std::vector<double> roots;
            const auto& original = *curves[channel];

            for (std::size_t i = 0; i + 1 < original.x.size(); ++i) {
                const double a = original.y[i], b = original.y[i + 1];

                if (!std::isfinite(measured[channel]))
                    throw std::runtime_error("invalid measured midscale density");
                if (measured[channel] < std::min(a, b) || measured[channel] > std::max(a, b))
                    continue;
                if (!(b > a))
                    throw std::runtime_error(
                        "measured midscale intersects a flat or decreasing characteristic segment");

                const double root = original.x[i]
                                    + (measured[channel] - a) / (b - a) * (original.x[i + 1] - original.x[i]);

                if (roots.empty() || std::abs(roots.back() - root) > 1e-5)
                    roots.push_back(root);
            }

            if (roots.size() != 1)
                throw std::runtime_error("measured midscale density has no unique increasing characteristic crossing");
            for (auto& x : curves[channel]->x)
                x -= static_cast<float>(roots[0]);

            data.notes.push_back(
                "source-midscale exposure reference, record " + std::to_string(channel)
                + ": Status-M=" + std::to_string(measured[channel]) + ", source logE=" + std::to_string(roots[0])
                + "; runtime coordinate is relative, not manufacturer normal exposure or an inferred lux-second calibration");
        }
    }

    SampledCurve sensitivity(const std::string& record)
    {
        const std::string variant = selection.sensitivity_variant.empty() ? selection.variant
                                                                          : selection.sensitivity_variant;

        std::vector<const Series*> parts;

        for (const auto& series : profile.series())
            if (series.kind == "spectral_sensitivity" && series.variant_id == variant && series.record == record
                && (selection.sensitivity_role.empty() || series.role == selection.sensitivity_role))
                parts.push_back(&series);

        if (parts.empty())
            throw std::runtime_error("missing spectral sensitivity record " + record);

        std::sort(parts.begin(), parts.end(), [](auto a, auto b) { return a->x.front() < b->x.front(); });

        SampledCurve result;

        for (const auto* part : parts) {
            const auto& s = *part;
            meta(s);

            if (s.interpolation != "linear_in_stored_coordinates" || s.x_quantity != "wavelength" || s.x_unit != "nm"
                || s.y_quantity != "log10_sensitivity"
                || (s.y_unit != "log10((erg/cm^2)^-1)" && s.y_unit != "relative_log10_sensitivity"))
                throw std::runtime_error("unsupported sensitivity units/interpolation: " + s.id);

            if (s.y_unit == "relative_log10_sensitivity" && !selection.allow_relative_sensitivity)
                throw std::runtime_error("relative sensitivity requires explicit reference-balanced diagnostic policy");

            const auto curve = native(s);

            if (!result.x.empty() && curve.x.front() <= result.x.back())
                throw std::runtime_error("overlapping sensitivity records are ambiguous");

            result.intervals.push_back({ curve.x.front(), curve.x.back() });
            result.x.insert(result.x.end(), curve.x.begin(), curve.x.end());
            result.y.insert(result.y.end(), curve.y.begin(), curve.y.end());
        }

        if (parts.size() > 1)
            data.notes.push_back(
                "segmented measured sensitivity; missing intervals contribute zero exposure weight, never a bridged curve");
        if (variant != selection.variant)
            data.notes.push_back("explicit sensitivity variant " + variant + " for characteristic "
                                 + selection.variant);

        return result;
    }

    SampledCurve spectrum(const std::string& reference, const std::string& role = "")
    {
        const auto& s = one("spectral_density", selection.variant, "none", role, reference);

        if (s.x_quantity != "wavelength" || s.x_unit != "nm" || s.y_quantity != "spectral_density"
            || s.y_unit != "density")
            throw std::runtime_error("a normalized shape cannot replace a measured density spectrum: " + s.id);

        if (selection.preserve_native_density_support || selection.print_status_a_coordinates
            || selection.color_reversal) {
            data.notes.push_back(
                "native density support retained; existing model outside-support rules remain explicit comparison policy: "
                + s.id);

            return native(s);
        }

        SampledCurve result;
        std::size_t held = 0;
        const auto count = static_cast<std::size_t>(std::floor((maximum - minimum) / step + 1e-6f)) + 1;

        for (std::size_t i = 0; i < count; ++i) {
            const float wavelength = minimum + static_cast<float>(i) * step;
            float value = 0;

            if (!s.sample(wavelength, value)) {
                if (!selection.hold_spectral_density_endpoints)
                    throw std::runtime_error(
                        "spectral density lacks grid coverage; an explicit endpoint policy is required: " + s.id);
                value = wavelength < s.x.front() ? s.y.front() : s.y.back();
                ++held;
            }

            result.x.push_back(wavelength);
            result.y.push_back(value);
        }

        if (held)
            data.notes.push_back("renderer-only endpoint hold at " + std::to_string(held) + " grid positions: " + s.id);

        return result;
    }
};
}  // namespace

bool
CompactProfileAdapter::available()
{
    return true;
}

bool
CompactProfileAdapter::prepare(const CompactProfileSelection& selection, Stage stage, float wavelength_min,
                               float wavelength_max, float wavelength_step, Data& result, std::string& error)
{
    result = {};
    error.clear();

    try {
        if (!std::isfinite(wavelength_min) || !std::isfinite(wavelength_max) || !std::isfinite(wavelength_step)
            || wavelength_min <= 0 || wavelength_step <= 0 || wavelength_max <= wavelength_min
            || (wavelength_max - wavelength_min) / wavelength_step > 10000)
            throw std::runtime_error("invalid compact preparation wavelength grid");

        if (selection.preserve_native_density_support && selection.hold_spectral_density_endpoints)
            throw std::runtime_error("choose one spectral density support policy");

        Preparation p { {}, {}, selection, wavelength_min, wavelength_max, wavelength_step, {} };

        if (!p.profile.load(selection.file))
            throw std::runtime_error(p.profile.error());

        p.metadata = Json::parse(p.profile.metadata_json());

        if (p.metadata.at("id") != p.profile.id() || p.metadata.at("schema_version") != p.profile.schema_version()
            || p.metadata.at("status") != p.profile.source_status()
            || p.metadata.at("stock").at("function") != p.profile.function()
            || p.metadata.at("stock").at("image_type") != p.profile.image_type()
            || p.metadata.at("stock").at("name") != p.profile.name()
            || p.metadata.at("stock").at("manufacturer") != p.profile.manufacturer()
            || p.metadata.at("filmviz_import").at("source_json_sha256") != p.profile.source_digest()
            || p.metadata.at("filmviz_import").at("source_revision") != p.profile.source_revision()
            || p.metadata.at("filmviz_import").at("policy_sha256") != p.profile.policy_digest()
            || p.metadata.at("filmviz_import").at("importer_version") != p.profile.importer_version())
            throw std::runtime_error("compact identity metadata mismatch");

        if (p.profile.source_status() != "source_reviewed" && !selection.allow_draft)
            throw std::runtime_error("non-reviewed compact data requires explicit allow_draft");

        const std::string function = stage == Stage::Print                                         ? "print"
                                     : (selection.monochrome_reversal || selection.color_reversal) ? "reversal"
                                                                                                   : "negative";

        if (p.profile.function() != function)
            throw std::runtime_error("unsupported stock function for this pipeline stage: " + p.profile.function());

        bool found_variant = false;

        for (const auto& v : p.metadata.at("variants")) {
            if (v.at("id") != selection.variant)
                continue;

            if (v.at("process_type") != function
                || v.at("image_polarity") != (function == "negative" ? "negative" : "positive"))
                throw std::runtime_error("variant process/polarity is incompatible with the existing pipeline");

            found_variant = true;
        }

        if (!found_variant)
            throw std::runtime_error("explicit compact variant is missing or unknown");

        p.data.id = p.profile.id();
        p.data.name = p.profile.name();
        p.data.variant = selection.variant;
        p.data.source_status = p.profile.source_status();
        p.data.source_digest = p.profile.source_digest();
        p.data.monochrome = p.profile.image_type() == "monochrome";
        p.data.reversal = function == "reversal";

        if (selection.own_dye_total_density && (stage != Stage::Negative || p.data.monochrome || p.data.reversal))
            throw std::runtime_error("diagnostic negative dye basis requires a colour negative");

        if (p.data.reversal && !p.data.monochrome && !selection.color_reversal)
            throw std::runtime_error(
                "color reversal requires a separately verified Status-A spectral-coordinate model");

        if (!p.data.monochrome && p.profile.image_type() != "color")
            throw std::runtime_error("unknown image type");

        if (!selection.monochrome_reference_variant.empty() && std::isnan(selection.monochrome_reference_density))
            throw std::runtime_error("reference development requires an explicit monochrome density reference");

        if (p.data.monochrome) {
            const std::string system = stage == Stage::Negative && !p.data.reversal ? "ISO_Status_M_blue"
                                                                                    : "diffuse_visual";

            p.data.characteristic.red_density = p.characteristic("monochrome", system);
            p.data.characteristic.green_density = p.data.characteristic.blue_density = p.data.characteristic.red_density;

            if (!std::isnan(selection.monochrome_reference_density)) {
                if (stage != Stage::Negative || !std::isfinite(selection.monochrome_reference_density)
                    || selection.relative_camera_stops || selection.source_midscale_reference
                    || selection.reversal_source_neutral_reference)
                    throw std::runtime_error(
                        "monochrome density reference requires one native camera exposure origin policy");

                const std::string reference_variant = selection.monochrome_reference_variant.empty()
                                                          ? selection.variant
                                                          : selection.monochrome_reference_variant;
                const auto& source = p.one("characteristic", reference_variant, "monochrome");

                if (source.x_quantity != "log10_exposure" || source.x_unit != "log10(lux*s)")
                    throw std::runtime_error("monochrome density reference requires native log exposure");

                const auto curve = p.characteristic("monochrome", system, reference_variant);
                const double target = selection.monochrome_reference_density;
                std::vector<double> roots;

                for (std::size_t i = 1; i < curve.x.size(); ++i) {
                    const double a = curve.y[i - 1], b = curve.y[i];

                    if (target < std::min(a, b) || target > std::max(a, b))
                        continue;
                    if (p.data.reversal ? !(b < a) : !(b > a))
                        throw std::runtime_error("monochrome reference intersects a flat or wrong-polarity segment");

                    const double root = curve.x[i - 1] + (target - a) / (b - a) * (curve.x[i] - curve.x[i - 1]);

                    if (roots.empty() || std::abs(roots.back() - root) > 1e-5)
                        roots.push_back(root);
                }

                if (roots.size() != 1)
                    throw std::runtime_error("monochrome density reference has no unique native crossing");

                p.data.monochrome_reference_log_exposure = roots.front();
                p.data.notes.push_back(
                    "Relative preview reference: AP0 middle gray at this stock's " + reference_variant
                    + " native density " + std::to_string(target) + " crossing, log exposure "
                    + std::to_string(roots.front())
                    + "; curves unchanged, not manufacturer normal exposure or physical speed calibration.");
            }

            if (stage == Stage::Negative) {
                p.data.sensitivity.red_sensitive_log = p.sensitivity("monochrome");
                p.data.sensitivity.green_sensitive_log = p.data.sensitivity.blue_sensitive_log
                    = p.data.sensitivity.red_sensitive_log;

                p.data.notes.push_back("single monochrome record mirrored only in the existing runtime container");
            }
        }
        else {
            if (!std::isnan(selection.monochrome_reference_density))
                throw std::runtime_error("monochrome density reference is not a colour-profile policy");

            const std::string system = stage == Stage::Negative && !p.data.reversal ? "ISO_Status_M" : "ISO_Status_A";

            p.data.characteristic.red_density = p.characteristic("R", system);
            p.data.characteristic.green_density = p.characteristic("G", system);
            p.data.characteristic.blue_density = p.characteristic("B", system);
            p.data.sensitivity.red_sensitive_log = p.sensitivity("R");
            p.data.sensitivity.green_sensitive_log = p.sensitivity("G");
            p.data.sensitivity.blue_sensitive_log = p.sensitivity("B");

            if (stage == Stage::Negative && p.data.reversal) {
                const auto shape = [&](const std::string& role) {
                    const auto& s = p.one("spectral_density", selection.variant, "none", role);
                    const bool peak = s.reference == "peak_normalized" && s.y_quantity == "normalized_dye_density"
                                      && s.y_unit == "dimensionless";
                    const bool collective = s.reference == "midscale_neutral" && s.y_quantity == "spectral_density"
                                            && s.y_unit == "density" && s.measurement_system == "diffuse_spectral";
                    const bool source_defined = selection.source_defined_reversal_dyes && s.reference == "unspecified"
                                                && s.y_quantity == "spectral_density" && s.y_unit == "density"
                                                && s.measurement_system == "diffuse_spectral";

                    if (s.x_quantity != "wavelength" || s.x_unit != "nm" || (!peak && !collective && !source_defined))
                        throw std::runtime_error(
                            "reversal requires a supported native dye basis or an explicit source-defined density-basis policy");

                    return p.native(s);
                };

                p.data.reversal_dye.cyan_density = shape("cyan");
                p.data.reversal_dye.magenta_density = shape("magenta");
                p.data.reversal_dye.yellow_density = shape("yellow");
                p.data.reversal_dye.visual_neutral_density = p.spectrum("midscale_neutral", "neutral");
                p.data.notes.push_back(
                    "Positive reversal: native source basis + Status-A inverse; no inferred base or borrowed dye amplitudes. Source exposure coordinates are preserved; scene-reference placement is a separate renderer policy.");

                if (selection.reversal_source_neutral_reference) {
                    const auto& original = p.one("characteristic", selection.variant, "G");

                    if (selection.relative_camera_stops || selection.source_midscale_reference
                        || original.x_quantity != "log10_exposure" || original.x_unit != "log10(lux*s)")
                        throw std::runtime_error(
                            "reversal neutral reference requires an absolute native exposure axis without another origin policy");

                    StatusADensityCoordinates coordinates;
                    StatusADensityCoordinates::Vec3 measured;
                    const auto& neutral = p.data.reversal_dye.visual_neutral_density;

                    if (!coordinates.initialize(p.data.reversal_dye)
                        || !StatusADensityCoordinates::measure_spectrum(
                            neutral, std::max(coordinates.minimum_wavelength(), double(neutral.x.front())),
                            std::min(coordinates.maximum_wavelength(), double(neutral.x.back())), measured))
                        throw std::runtime_error("cannot measure this reversal stock's own neutral spectrum");

                    const auto& curve = p.data.characteristic.green_density;
                    std::vector<double> roots;

                    for (std::size_t i = 1; i < curve.x.size(); ++i) {
                        const double a = curve.y[i - 1], b = curve.y[i];

                        if (measured[1] < std::min(a, b) || measured[1] > std::max(a, b))
                            continue;
                        if (!(b < a))
                            throw std::runtime_error("reversal neutral reference intersects a non-descending segment");

                        const double root = curve.x[i - 1]
                                            + (measured[1] - a) / (b - a) * (curve.x[i] - curve.x[i - 1]);

                        if (roots.empty() || std::abs(roots.back() - root) > 1e-5)
                            roots.push_back(root);
                    }

                    if (roots.size() != 1)
                        throw std::runtime_error("reversal neutral reference has no unique measured green crossing");

                    p.data.reversal_reference_log_exposure = roots.front();
                    p.data.notes.push_back(
                        "Renderer-relative preview origin: AP0 middle gray maps to common source logE="
                        + std::to_string(roots.front())
                        + " where own G characteristic equals own neutral-spectrum Status-A G="
                        + std::to_string(measured[1])
                        + ". No channel-axis shifts, output-gray fit, EI intercept or manufacturer N is asserted.");
                }
            }
            else if (stage == Stage::Negative) {
                if (selection.own_dye_total_density) {
                    if (selection.source_midscale_reference)
                        throw std::runtime_error(
                            "own-CMY total-density basis requires an independent exposure reference");

                    const auto shape = [&](const char* role) {
                        const auto& s = p.one("spectral_density", selection.variant, "none", role);
                        const bool normalized = s.y_quantity == "normalized_dye_density" && s.y_unit == "dimensionless"
                                                && s.reference == "peak_normalized";

                        const bool source_defined = s.y_quantity == "spectral_density" && s.y_unit == "density"
                                                    && (s.reference == "unspecified"
                                                        || s.reference == "d_min_subtracted");

                        if ((!normalized && !source_defined) || s.x_quantity != "wavelength" || s.x_unit != "nm"
                            || s.measurement_system != "diffuse_spectral")
                            throw std::runtime_error("unsupported own-CMY negative dye semantics: " + s.id);

                        p.meta(s);

                        auto curve = p.native(s);

                        return curve;
                    };

                    p.data.own_negative_dye.cyan_density = shape("cyan");
                    p.data.own_negative_dye.magenta_density = shape("magenta");
                    p.data.own_negative_dye.yellow_density = shape("yellow");
                    p.data.notes.push_back(
                        "APPROXIMATE total-density own-CMY basis: measured D-min/neutral references, if present, are deliberately unused; signed source shapes retained, total optical density constrained nonnegative. Computational zero is not measured D-min.");
                }
                else {
                    p.data.notes.push_back(
                        selection.align_density_basis_to_grid
                            ? "negative dye basis uses supported points on the requested wavelength lattice"
                            : "diagnostic compatibility: dye basis starts at the source's native first wavelength");
                    p.data.notes.push_back(
                        selection.uniform_sensitivity_prior
                            ? "sensitivity priors use uniform wavelength samples, independent of digitizer knot density"
                            : "diagnostic compatibility: sensitivity priors count native knots equally");
                    p.data.minimum_density = p.spectrum("d_min");
                    p.data.midscale_density = p.spectrum("midscale_neutral");

                    for (float wavelength = wavelength_min; wavelength <= wavelength_max + .001f;
                         wavelength += wavelength_step) {
                        const float minimum = p.data.minimum_density.sample(wavelength,
                                                                            std::numeric_limits<float>::quiet_NaN());
                        const float neutral = p.data.midscale_density.sample(wavelength,
                                                                             std::numeric_limits<float>::quiet_NaN());

                        if (!std::isfinite(minimum) || !std::isfinite(neutral))
                            continue;  // Outside measured support.
                        if (minimum < 0 || neutral + 1e-6f < minimum)
                            throw std::runtime_error(
                                "native spectral reference is inconsistent: negative D-min or midscale below D-min at "
                                + std::to_string(wavelength)
                                + " nm; source review required, no clipping/substitution applied");
                    }

                    p.align_midscale_reference();
                    p.data.notes.push_back(
                        "existing sensitivity-window dye-basis estimation retained; not a measured independent dye basis");
                }
            }
            else {
                auto amplitudes = selection.print_density_amplitudes;

                if (selection.print_status_a_coordinates
                    && std::any_of(amplitudes.begin(), amplitudes.end(), [](double x) { return std::isfinite(x); }))
                    throw std::runtime_error(
                        "native Status-A coordinates cannot be combined with legacy print amplitudes");

                const auto usable = [](const auto& values) {
                    return std::all_of(values.begin(), values.end(),
                                       [](double value) { return std::isfinite(value) && value > 0; });
                };

                if (!usable(amplitudes)) {
                    // Explicit-package diagnostics resolve the same policy file;
                    // no stock-specific constants or another stock's values are used.
                    std::ifstream input(std::filesystem::path(selection.file).parent_path().parent_path()
                                        / "renderer-policies.json");

                    if (input) {
                        const auto policy_document = Json::parse(input);

                        for (const auto& policy : policy_document.at("policies")) {
                            if (policy.at("stock") == p.data.id && policy.at("variant") == p.data.variant
                                && policy.contains("print_density_amplitudes"))
                                amplitudes = policy.at("print_density_amplitudes").get<std::array<double, 3>>();
                        }
                    }
                }

                if (!usable(amplitudes) && !selection.print_status_a_coordinates)
                    throw std::runtime_error(
                        "stock-specific print density calibration is required; no print amplitudes are inferred or borrowed");

                p.data.print_status_a_coordinates = selection.print_status_a_coordinates;

                if (selection.print_status_a_coordinates) {
                    const auto lad
                        = p.metadata.at("stock").at("metadata").at("published_lad_reference").at("status_a_density");

                    for (int j = 0; j < 3; ++j)
                        p.data.print_lad[j] = lad.at(j == 0 ? "R" : j == 1 ? "G" : "B");

                    p.data.notes.push_back(
                        "native Status-A fixed C/M/Y basis inverse; no additive base or neutral residual. Own published LAD used as printer timing reference, not spectral-patch identity.");
                }

                p.data.print_density_amplitudes = selection.print_status_a_coordinates
                                                      ? std::array<double, 3> { 1, 1, 1 }
                                                      : amplitudes;
                p.data.print_dye.visual_neutral_density = p.spectrum("midscale_neutral", "neutral");
                p.data.print_dye.cyan_density = p.spectrum("midscale_neutral", "cyan");
                p.data.print_dye.magenta_density = p.spectrum("midscale_neutral", "magenta");
                p.data.print_dye.yellow_density = p.spectrum("midscale_neutral", "yellow");

                if (!selection.print_status_a_coordinates)
                    p.data.notes.push_back(
                        "print density amplitudes supplied by this stock's explicit renderer calibration policy");
            }
        }

        p.data.notes.push_back(
            "native characteristic endpoints retain existing processor clamping; no fabricated tails");
        p.data.notes.push_back(
            "sensitivity contributes zero outside native wavelength support, as in the existing processor");
        p.effects();

        if (selection.own_dye_total_density) {
            p.data.grain = FilmGrainCurves();
            p.data.notes.push_back(
                "Approximate negative grain disabled; no unverified aperture or dye-noise interpretation is supplied. Native MTF is retained.");
        }

        result = std::move(p.data);

        return true;
    } catch (const std::exception& exception) {
        error = exception.what();

        return false;
    }
}
