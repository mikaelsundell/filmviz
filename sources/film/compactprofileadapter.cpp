// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "compactprofileadapter.h"
#include "compactfilmprofile.h"

#include <algorithm>
#include <cmath>
#include <limits>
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

    /**
     * The selected variant when it publishes this kind; otherwise the first variant that does
     * (for example MTF or sensitivity measured only at the recommended development).
     */
    std::string variant_publishing(const std::string& kind) const
    {
        const auto publishes = [&](const std::string& variant) {
            for (const auto& group : metadata.at("measurement_groups"))
                if (group.at("kind") == kind && group.at("variant") == variant
                    && group.at("availability") == "available"
                    && (!group.at("series").empty() || !group.at("observations").empty()))
                    return true;

            return false;
        };

        if (publishes(selection.variant))
            return selection.variant;

        for (const auto& variant : metadata.at("variants"))
            if (publishes(variant.at("id")))
                return variant.at("id");

        return selection.variant;
    }

    void effects()
    {
        const std::string variant = variant_publishing("mtf");
        const std::string grain_variant = variant_publishing("granularity");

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
            data.notes.push_back("MTF from variant " + variant + ", grain from variant " + grain_variant
                                 + "; the selected development publishes neither");
    }

    const Series& one(const std::string& kind, const std::string& variant, const std::string& record,
                      const std::string& role = "", const std::string& reference = "")
    {
        const Series* found = nullptr;

        for (const auto& s : profile.series()) {
            if (s.kind != kind || s.variant_id != variant || s.record != record || (!role.empty() && s.role != role)
                || (!reference.empty() && s.reference != reference))
                continue;

            if (found)
                throw std::runtime_error("ambiguous " + kind + " record " + record);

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

    /**
     * One characteristic series per record. When a variant publishes the curves on two charts
     * (log H and camera stops), the chart with the widest exposure domain is used. The producer
     * publishes every characteristic with grey at x = 0: scene middle grey on camera films
     * (`middle_grey`), the printer exposure that prints grey on print films (`print_grey_aim`).
     */
    const Series& characteristic_series(const std::string& record, const std::string& system,
                                        const std::string& origin, const std::string& variant = "")
    {
        const auto& selected = variant.empty() ? selection.variant : variant;
        const Series* found = nullptr;

        for (const auto& s : profile.series())
            if (s.kind == "characteristic" && s.variant_id == selected && s.record == record
                && (!found || s.x.back() - s.x.front() > found->x.back() - found->x.front()))
                found = &s;

        if (!found)
            throw std::runtime_error("missing characteristic record " + record + " in variant " + selected);

        const auto& s = *found;
        meta(s);

        if (s.interpolation != "linear_in_stored_coordinates")
            throw std::runtime_error("selected curve has no declared interpolation rule");
        if (s.y_quantity != "density" || s.y_unit != "density" || s.reference != "gross"
            || s.measurement_system != system || s.x_scale != "linear")
            throw std::runtime_error("unsupported characteristic quantity, density system or reference: " + s.id);
        if (s.x_quantity != "log10_relative_exposure" || s.x_unit != "log10(relative_exposure)")
            throw std::runtime_error("characteristic needs a log10 relative exposure axis: " + s.id);
        if (meta(s).at("x").value("origin", "") != origin)
            throw std::runtime_error("characteristic " + s.id + " must have x.origin " + origin
                                     + "; reinstall profiles published with grey at x = 0");

        return s;
    }

    SampledCurve characteristic(const std::string& record, const std::string& system, const std::string& origin,
                                const std::string& variant = "")
    {
        return native(characteristic_series(record, system, origin, variant));
    }

    /** Density the characteristic reaches at x = 0, as the producer recorded it. */
    double grey_density(const std::string& record, const std::string& system, const std::string& origin)
    {
        return meta(characteristic_series(record, system, origin)).at("x").at("alignment").at("reference_density");
    }


    /**
     * The record's spectral sensitivity. Where a stock publishes one record at several density
     * criteria (y.criterion, black-and-white sheets), the lowest criterion, the speed-related toe,
     * is used. Values are relative to the chart peak; exposure is computed as a ratio to middle grey,
     * so the absolute level is not needed.
     */
    SampledCurve sensitivity(const std::string& record)
    {
        const std::string variant = variant_publishing("spectral_sensitivity");
        const Series* found = nullptr;
        double found_criterion = std::numeric_limits<double>::infinity();
        int candidates = 0;

        const auto criterion = [&](const Series& s) {
            for (const auto& group : metadata.at("measurement_groups"))
                if (group.at("id") == s.group_id && group.at("variant") == s.variant_id)
                    for (const auto& item : group.at("series"))
                        if (item.at("id") == s.id && item.at("y").contains("criterion")) {
                            // density_<value>_above_d_min
                            const auto text = item.at("y").at("criterion").get<std::string>();
                            const auto start = text.find_first_of("0123456789");

                            if (start != std::string::npos)
                                return std::stod(text.substr(start));
                        }

            return std::numeric_limits<double>::quiet_NaN();
        };

        for (const auto& series : profile.series()) {
            if (series.kind != "spectral_sensitivity" || series.variant_id != variant || series.record != record)
                continue;

            ++candidates;
            const double value = criterion(series);

            if (!found || value < found_criterion) {
                found = &series;
                found_criterion = value;
            }
        }

        if (!found)
            throw std::runtime_error("missing spectral sensitivity record " + record);
        if (candidates > 1 && !std::isfinite(found_criterion))
            throw std::runtime_error("several sensitivity curves for record " + record + " without a density criterion");

        const auto& s = *found;
        meta(s);

        if (s.interpolation != "linear_in_stored_coordinates" || s.x_quantity != "wavelength" || s.x_unit != "nm"
            || s.y_quantity != "log10_sensitivity" || s.y_unit != "relative_log10_sensitivity")
            throw std::runtime_error("unsupported sensitivity units/interpolation: " + s.id);

        if (variant != selection.variant)
            data.notes.push_back("spectral sensitivity from variant " + variant);

        return native(s);
    }

    /**
     * A dye curve restored to density: the published peak-normalized shape times y.peak_value,
     * on the y.peak_reference basis the caller requires.
     */
    SampledCurve dye_density(const std::string& role, const std::string& peak_reference)
    {
        const auto& s = one("spectral_density", selection.variant, "none", role);
        const auto& y = meta(s).at("y");

        if (s.x_quantity != "wavelength" || s.x_unit != "nm" || s.y_quantity != "normalized_dye_density"
            || s.reference != "peak_normalized" || !y.contains("peak_value")
            || y.value("peak_reference", "") != peak_reference)
            throw std::runtime_error("dye curve lacks a " + peak_reference + " density scale: " + s.id);

        auto curve = native(s);
        const float peak = y.at("peak_value").get<float>();

        for (auto& value : curve.y)
            value *= peak;

        return curve;
    }

    SampledCurve spectrum(const std::string& reference, const std::string& role = "")
    {
        const auto& s = one("spectral_density", selection.variant, "none", role, reference);

        if (s.x_quantity != "wavelength" || s.x_unit != "nm" || s.y_quantity != "spectral_density"
            || s.y_unit != "density")
            throw std::runtime_error("a normalized shape cannot replace a measured density spectrum: " + s.id);

        if (selection.preserve_native_density_support || selection.color_reversal) {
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

        const std::string function = p.profile.function();

        if (stage == Stage::Print ? function != "print" : function != "negative" && function != "reversal")
            throw std::runtime_error("unsupported stock function for this pipeline stage: " + p.profile.function());
        if (stage == Stage::Negative
            && (selection.color_reversal || selection.monochrome_reversal) != (function == "reversal"))
            throw std::runtime_error("selection and stock disagree on reversal processing");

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
        if (p.data.reversal && (p.data.monochrome != selection.monochrome_reversal))
            throw std::runtime_error("selection and stock disagree on the reversal image type");
        if (!p.data.monochrome && p.profile.image_type() != "color")
            throw std::runtime_error("unknown image type");

        const std::string origin = stage == Stage::Print ? "print_grey_aim" : "middle_grey";

        if (p.data.monochrome) {
            const std::string system = stage == Stage::Negative && !p.data.reversal ? "ISO_Status_M_blue"
                                                                                    : "diffuse_visual";

            p.data.characteristic.red_density = p.characteristic("monochrome", system, origin);
            p.data.characteristic.green_density = p.data.characteristic.blue_density = p.data.characteristic.red_density;

            if (stage == Stage::Negative) {
                // Published with middle grey at x = 0 (gross density 1.0 on the reference development).
                p.data.monochrome_reference_log_exposure = 0;
                p.data.middle_grey_log_exposure = 0;

                p.data.sensitivity.red_sensitive_log = p.sensitivity("monochrome");
                p.data.sensitivity.green_sensitive_log = p.data.sensitivity.blue_sensitive_log
                    = p.data.sensitivity.red_sensitive_log;

                p.data.notes.push_back("single monochrome record mirrored only in the existing runtime container");
            }
        }
        else {
            const std::string system = stage == Stage::Negative && !p.data.reversal ? "ISO_Status_M" : "ISO_Status_A";

            p.data.characteristic.red_density = p.characteristic("R", system, origin);
            p.data.characteristic.green_density = p.characteristic("G", system, origin);
            p.data.characteristic.blue_density = p.characteristic("B", system, origin);
            p.data.middle_grey_log_exposure = 0;  // Published with grey at x = 0.
            p.data.sensitivity.red_sensitive_log = p.sensitivity("R");
            p.data.sensitivity.green_sensitive_log = p.sensitivity("G");
            p.data.sensitivity.blue_sensitive_log = p.sensitivity("B");

            if (stage == Stage::Negative && p.data.reversal) {
                const auto shape = [&](const std::string& role) {
                    const auto& s = p.one("spectral_density", selection.variant, "none", role);

                    if (s.x_quantity != "wavelength" || s.x_unit != "nm" || s.reference != "peak_normalized"
                        || s.y_quantity != "normalized_dye_density" || s.y_unit != "dimensionless")
                        throw std::runtime_error("reversal requires peak-normalized dye curves: " + s.id);

                    return p.native(s);
                };

                p.data.reversal_dye.cyan_density = shape("cyan");
                p.data.reversal_dye.magenta_density = shape("magenta");
                p.data.reversal_dye.yellow_density = shape("yellow");
                p.data.reversal_dye.visual_neutral_density = p.spectrum("midscale_neutral", "neutral");
                p.data.notes.push_back("Positive reversal: native dye basis + Status-A inverse");
            }
            else if (stage == Stage::Negative) {
                if (selection.own_dye_total_density) {
                    const auto shape = [&](const char* role) {
                        const auto& s = p.one("spectral_density", selection.variant, "none", role);

                        if (s.y_quantity != "normalized_dye_density" || s.y_unit != "dimensionless"
                            || s.reference != "peak_normalized" || s.x_quantity != "wavelength" || s.x_unit != "nm"
                            || s.measurement_system != "diffuse_spectral")
                            throw std::runtime_error("unsupported own-CMY negative dye semantics: " + s.id);

                        return p.native(s);
                    };

                    p.data.own_negative_dye.cyan_density = shape("cyan");
                    p.data.own_negative_dye.magenta_density = shape("magenta");
                    p.data.own_negative_dye.yellow_density = shape("yellow");
                    p.data.notes.push_back(
                        "APPROXIMATE total-density own-CMY basis (diagnostic): measured D-min/neutral references are deliberately unused; total optical density constrained nonnegative.");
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

                    p.data.notes.push_back(
                        "existing sensitivity-window dye-basis estimation retained; not a measured independent dye basis");
                }
            }
            else {
                // Every colour print: native Status-A fixed C/M/Y basis. The printer-timing grey aim
                // is the density each record reaches at x = 0: the Status A of the print's own
                // midscale neutral, as the producer measured it.
                p.data.print_status_a_coordinates = true;
                p.data.print_dye.visual_neutral_density = p.spectrum("midscale_neutral", "neutral");
                p.data.print_dye.cyan_density = p.dye_density("cyan", "midscale_neutral");
                p.data.print_dye.magenta_density = p.dye_density("magenta", "midscale_neutral");
                p.data.print_dye.yellow_density = p.dye_density("yellow", "midscale_neutral");

                const char* records[] = { "R", "G", "B" };

                for (int j = 0; j < 3; ++j)
                    p.data.print_grey_status_a[j]
                        = static_cast<float>(p.grey_density(records[j], "ISO_Status_A", "print_grey_aim"));

                p.data.notes.push_back(
                    "native Status-A fixed C/M/Y basis inverse; printer timing aims at the Status A of the print's own midscale neutral");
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
