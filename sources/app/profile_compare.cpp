// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "filmdensitycalibration.h"
#include "filmpipeline.h"
#include "inputtransform.h"
#include <OpenImageIO/imageio.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>

namespace {
using Json = nlohmann::json;
using RGB = std::array<float, 3>;
using Clock = std::chrono::steady_clock;
struct Sample {
    RGB input;
    int row, column, columns;
    std::string kind;
};
std::vector<Sample>
samples()
{
    std::vector<Sample> result;

    for (int i = 0; i < 65; ++i) {
        const float y = .18f * std::exp2(-8.0f + i * .25f);

        result.push_back({ { y, y, y }, 0, i, 65, "neutral_exposure_ramp" });
    }

    const RGB swatches[] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 },     { 1, 1, 0 },
                             { 0, 1, 1 }, { 1, 0, 1 }, { 1, .4f, .1f }, { .1f, .4f, 1 } };

    for (int c = 0; c < 8; ++c)
        for (int i = 0; i < 17; ++i) {
            RGB input = swatches[c];

            for (auto& value : input)
                value *= std::exp2(-4.0f + i * .5f);

            result.push_back({ input, 1 + c, i, 17, "synthetic_color_exposure_ramp" });
        }

    const float levels[] = { 0, .02f, .18f, .5f, 1 };

    for (int b = 0; b < 5; ++b)
        for (int g = 0; g < 5; ++g)
            for (int r = 0; r < 5; ++r)
                result.push_back({ { levels[r], levels[g], levels[b] }, 9 + b, g * 5 + r, 25, "synthetic_ap0_cube" });

    return result;
}

CompactProfileSelection
selection(const Json& value)
{
    CompactProfileSelection result;

    result.file = value.at("file");
    result.variant = value.at("variant");
    result.sensitivity_variant = value.value("sensitivity_variant", "");
    result.sensitivity_role = value.value("sensitivity_role", "");
    result.print_status_a_coordinates = value.value("print_status_a_coordinates", false);

    if (value.contains("source_log_exposure_per_coordinate"))
        result.source_log_exposure_per_coordinate = value.at("source_log_exposure_per_coordinate");

    result.source_exposure_coordinate_origin = value.value("source_exposure_coordinate_origin", 0.0);
    result.source_midscale_reference = value.value("source_midscale_reference", false);
    result.color_reversal = value.value("color_reversal", false);
    result.reversal_source_neutral_reference = value.value("reversal_source_neutral_reference", false);
    result.source_defined_reversal_dyes = value.value("source_defined_reversal_dyes", false);
    result.characteristic_group = value.value("characteristic_group", "");
    result.own_dye_total_density = value.value("own_dye_total_density",
                                               value.value("diagnostic_negative_dye_basis", false));

    if (value.contains("monochrome_reference_density"))
        result.monochrome_reference_density = value.at("monochrome_reference_density");

    result.monochrome_reference_variant = value.value("monochrome_reference_variant", "");
    result.effects_variant = value.value("effects_variant", "");
    result.granularity_variant = value.value("granularity_variant", "");
    result.monochrome_reversal = value.value("monochrome_reversal", false);

    if (value.contains("print_density_amplitudes"))
        result.print_density_amplitudes = value.at("print_density_amplitudes").get<std::array<double, 3>>();

    result.relative_camera_stops = value.value("relative_camera_stops", false);
    result.allow_draft = value.value("allow_draft", false);
    result.allow_relative_sensitivity = value.value("allow_relative_sensitivity", false);
    result.hold_spectral_density_endpoints = value.value("hold_spectral_density_endpoints", false);
    result.preserve_native_density_support = value.value("preserve_native_density_support", false);
    result.align_density_basis_to_grid = value.value("align_density_basis_to_grid", true);
    result.uniform_sensitivity_prior = value.value("uniform_sensitivity_prior", true);

    if (value.contains("stop_zero_log_exposure"))
        result.stop_zero_log_exposure = value.at("stop_zero_log_exposure");

    if (value.contains("log_exposure_per_stop"))
        result.log_exposure_per_stop = value.at("log_exposure_per_stop");

    return result;
}

Json
trace(const FilmPipeline::Result& r)
{
    const auto exposure = [](const FilmExposure& d) { return RGB { d.red, d.green, d.blue }; };

    const auto density = [](const FilmDensity& d) { return RGB { d.red, d.green, d.blue }; };

    return { { "negative_exposure", exposure(r.negative_exposure) },
             { "negative_status_m", density(r.negative_status_m_density) },
             { "calibrated_negative", density(r.calibrated_negative_density) },
             { "color_response_negative", density(r.color_response_negative_density) },
             { "print_exposure", exposure(r.print_exposure) },
             { "reversal_status_a", density(r.reversal_status_a_density) },
             { "reversal_dye_coordinates", density(r.reversal_dye_coordinates) },
             { "reversal_model_residual", r.reversal_model_residual },
             { "print_density", density(r.print_density) },
             { "print_dye_coordinates", density(r.print_dye_coordinates) },
             { "print_model_residual", r.print_model_residual },
             { "ap0", r.ap0 },
             { "rec709_gamma24", r.rec709_gamma24 } };
}

void
write_image(const std::filesystem::path& path, const std::vector<float>& pixels, bool linear)
{
    auto output = OIIO::ImageOutput::create(path.string());
    OIIO::ImageSpec spec(520, 14 * 24, 3, linear ? OIIO::TypeDesc::FLOAT : OIIO::TypeDesc::UINT8);

    spec.attribute("oiio:ColorSpace", linear ? "ACES2065-1" : "Gamma2.4 Rec.709");

    if (!output || !output->open(path.string(), spec))
        throw std::runtime_error("could not create comparison image " + path.string());

    if (!output->write_image(OIIO::TypeDesc::FLOAT, pixels.data()) || !output->close())
        throw std::runtime_error("could not write comparison image " + path.string());
}

struct Metric {
    double squared = 0, maximum = 0, scaled_maximum = 0;
    std::size_t count = 0;
    void add(double a, double b)
    {
        if (!std::isfinite(a) || !std::isfinite(b))
            throw std::runtime_error("non-finite stage output");

        const double delta = std::abs(a - b);

        squared += delta * delta;
        maximum = std::max(maximum, delta);
        scaled_maximum = std::max(scaled_maximum, delta / std::max(1.0, std::abs(a)));
        ++count;
    }

    Json json() const
    {
        return { { "rms", std::sqrt(squared / std::max<std::size_t>(1, count)) },
                 { "maximum_absolute", maximum },
                 { "maximum_scaled", scaled_maximum },
                 { "components", count } };
    }
};

double
initialize(FilmPipeline& pipeline, const FilmPipeline::Settings& settings)
{
    const auto start = Clock::now();

    if (!pipeline.initialize(settings))
        throw std::runtime_error(pipeline.error());

    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

Json
compare(const Json& config, const std::filesystem::path& directory, const std::vector<Sample>& chart_input)
{
    auto input = chart_input;
    const int dense_size = config.value("dense_cube_size", 0);

    if (dense_size < 0 || dense_size == 1 || dense_size > 33)
        throw std::runtime_error("invalid dense cube size");

    for (int b = 0; b < dense_size; ++b)
        for (int g = 0; g < dense_size; ++g)
            for (int r = 0; r < dense_size; ++r)
                input.push_back(
                    { { float(r) / (dense_size - 1), float(g) / (dense_size - 1), float(b) / (dense_size - 1) },
                      -1,
                      0,
                      1,
                      "dense_ap0_cube" });

    const auto linear_stops = config.value("linear_cube_exposure_stops", std::vector<int> { 0 });

    if (linear_stops.empty() || linear_stops.size() > 17)
        throw std::runtime_error("invalid linear-cube exposure count");

    for (int stop : linear_stops)
        if (stop < -16 || stop > 16)
            throw std::runtime_error("invalid linear-cube exposure stop");

    const auto linear_cube = [&](const char* size_key, const char* color_space, const char* kind) {
        const int size = config.value(size_key, 0);

        if (size < 0 || size == 1 || size > 33)
            throw std::runtime_error("invalid linear color cube size");

        if (!size)
            return;

        InputTransform::Encoding encoding;
        const std::string resources = config.at("resources");

        if (!InputTransform::parse_encoding(color_space, encoding, resources))
            throw std::runtime_error(std::string("input transform unavailable: ") + color_space);

        const InputTransform transform(encoding, resources);

        for (int stop : linear_stops)
            for (int b = 0; b < size; ++b)
                for (int g = 0; g < size; ++g)
                    for (int r = 0; r < size; ++r) {
                        auto ap0 = transform.to_ap0(
                            { float(r) / (size - 1), float(g) / (size - 1), float(b) / (size - 1) });

                        for (auto& value : ap0)
                            value *= std::exp2(float(stop));

                        input.push_back({ ap0, -1, 0, 1, std::string(kind) + "_ev" + std::to_string(stop) });
                    }
    };

    linear_cube("linear_rec709_cube_size", "Linear Rec.709 (sRGB)", "dense_linear_rec709_cube");
    linear_cube("linear_rec2020_cube_size", "Linear Rec.2020", "dense_linear_rec2020_cube");

    const std::string id = config.at("id");

    if (id.empty()
        || id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_")
               != std::string::npos)
        throw std::runtime_error("unsafe comparison case ID");

    FilmPipeline::Settings reference;

    reference.resources_directory = config.at("resources");
    reference.negative_profile = config.at("negative");
    reference.print_profile = config.at("print");
    reference.negative_zero_stop_log_exposure = config.value("negative_zero_stop_log_exposure",
                                                             std::numeric_limits<float>::quiet_NaN());

    FilmPipeline::Settings candidate = reference;

    reference.wavelength_min_nm = candidate.wavelength_min_nm = config.value("wavelength_min_nm", 380.0f);
    reference.wavelength_max_nm = candidate.wavelength_max_nm = config.value("wavelength_max_nm", 700.0f);
    reference.color_density = candidate.color_density = config.value("color_density", 0.0f);
    candidate.negative_zero_stop_log_exposure = config.value("candidate_zero_stop_log_exposure",
                                                             reference.negative_zero_stop_log_exposure);
    reference.prepared_profile_tables = config.value("reference_prepared_profile_tables", true);
    candidate.prepared_profile_tables = config.value("prepared_profile_tables", true);

    if (config.contains("reference_compact_negative"))
        reference.compact_negative = selection(config.at("reference_compact_negative"));

    if (config.contains("reference_compact_print"))
        reference.compact_print = selection(config.at("reference_compact_print"));

    const bool compact_reference = true;

    if (config.contains("compact_negative"))
        candidate.compact_negative = selection(config.at("compact_negative"));

    if (config.contains("compact_print"))
        candidate.compact_print = selection(config.at("compact_print"));

    FilmPipeline baseline, compact;
    Json report
        = { { "id", id },
            { "configuration", config },
            { "source_review", "unchanged" },
            { "gpu_verification", "not_run" },
            { "grain_and_mtf", "disabled" },
            { "reference_label",
              config.value("reference_label", compact_reference ? "Compact reference" : "Native catalog reference") },
            { "candidate_label", config.value("candidate_label", "Compact candidate") },
            { "reference_uses_compact", compact_reference },
            { "negative_source", candidate.compact_negative.file.empty() ? "catalog native" : "explicit native" },
            { "print_source", candidate.print_profile == "none"      ? "none"
                              : candidate.compact_print.file.empty() ? "reference"
                                                                     : "compact" } };

    try {
        report["reference_initialize_ms"] = initialize(baseline, reference);
        report["compact_initialize_ms"] = initialize(compact, candidate);
    } catch (const std::exception& e) {
        report["status"] = "blocked";
        report["error"] = e.what();

        return report;
    }

    report["preparation_notes"] = compact.preparation_notes();
    report["reference_preparation_notes"] = baseline.preparation_notes();

    const std::size_t values = 520 * 14 * 24 * 3;
    std::vector<float> reference_ap0(values), compact_ap0(values), reference_preview(values), compact_preview(values),
        difference(values);

    std::map<std::string, Metric> metrics;
    Json traces = Json::array();
    Json solver_summary = Json::object();
    std::map<std::string, std::vector<double>> solver_residuals;
    double reference_render_ms = 0, compact_render_ms = 0;
    int print_projection_count = 0;
    double print_maximum_model_residual = 0;
    Json print_projected_samples = Json::array();
    Json reversal_projected_samples = Json::array();
    double reversal_maximum_residual = 0;

    for (const auto& sample : input) {
        auto start = Clock::now();
        const auto a = baseline.process(sample.input);

        reference_render_ms += std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        start = Clock::now();

        const auto b = compact.process(sample.input);

        compact_render_ms += std::chrono::duration<double, std::milli>(Clock::now() - start).count();

        if (!a.valid || !b.valid)
            throw std::runtime_error(id + ": invalid rendered sample "
                                     + Json({ { "input", sample.input },
                                              { "reference_reversal_target",
                                                { a.reversal_status_a_density.red, a.reversal_status_a_density.green,
                                                  a.reversal_status_a_density.blue } },
                                              { "candidate_reversal_target",
                                                { b.reversal_status_a_density.red, b.reversal_status_a_density.green,
                                                  b.reversal_status_a_density.blue } } })
                                           .dump());

        print_projection_count += int(b.print_coordinate_projected);

        if (b.print_coordinate_projected)
            print_projected_samples.push_back(
                { { "input_ap0", sample.input },
                  { "print_target", { b.print_density.red, b.print_density.green, b.print_density.blue } },
                  { "amounts",
                    { b.print_dye_coordinates.red, b.print_dye_coordinates.green, b.print_dye_coordinates.blue } },
                  { "residual", b.print_model_residual } });
        for (double v : b.print_model_residual)
            print_maximum_model_residual = std::max(print_maximum_model_residual, std::abs(v));
        for (double v : b.reversal_model_residual)
            reversal_maximum_residual = std::max(reversal_maximum_residual, std::abs(v));
        if (b.reversal_coordinate_projected)
            reversal_projected_samples.push_back(
                { { "input_ap0", sample.input },
                  { "target",
                    { b.reversal_status_a_density.red, b.reversal_status_a_density.green,
                      b.reversal_status_a_density.blue } },
                  { "amounts",
                    { b.reversal_dye_coordinates.red, b.reversal_dye_coordinates.green,
                      b.reversal_dye_coordinates.blue } },
                  { "residual", b.reversal_model_residual } });

        const Json at = trace(a), bt = trace(b);

        for (const auto& item : at.items())
            for (int c = 0; c < 3; ++c)
                metrics[item.key()].add(item.value()[c].get<double>(), bt.at(item.key())[c].get<double>());

        Json solves = Json::object();

        if (config.value("solver_diagnostics", false)) {
            for (const auto& entry :
                 { std::make_pair("reference", &baseline), std::make_pair("candidate", &compact) }) {
                const auto* calibration = entry.second->negative_density_calibration();

                if (!calibration)
                    continue;

                const auto solved = calibration->solve(entry.second == &baseline ? a.negative_status_m_density
                                                                                 : b.negative_status_m_density);
                auto& stats = solver_summary[entry.first];

                if (stats.is_null())
                    stats
                        = { { "bounded_solver", true }, { "count", 0 },     { "invalid", 0 },    { "closed", 0 },
                            { "stationary", 0 },        { "projected", 0 }, { "unresolved", 0 }, { "below_floor", 0 } };

                const auto increment = [&](const char* name, bool condition) {
                    stats[name] = stats[name].get<int>() + int(condition);
                };

                increment("count", true);
                increment("invalid", !solved.valid);
                increment("closed", solved.converged);
                increment("projected", !solved.converged && solved.stationary);

                double maximum_residual = 0;

                for (double value : solved.residual)
                    maximum_residual = std::max(maximum_residual, std::abs(value));

                solver_residuals[entry.first].push_back(maximum_residual);
                auto& kind = stats["by_probe_kind"][sample.kind];

                if (kind.is_null())
                    kind = { { "count", 0 },
                             { "closed", 0 },
                             { "projected", 0 },
                             { "maximum_absolute_density_residual", -1.0 } };

                kind["count"] = kind["count"].get<int>() + 1;
                kind["closed"] = kind["closed"].get<int>() + int(solved.converged);
                kind["projected"] = kind["projected"].get<int>() + int(!solved.converged && solved.stationary);

                if (maximum_residual > kind["maximum_absolute_density_residual"].get<double>()) {
                    kind["maximum_absolute_density_residual"] = maximum_residual;
                    kind["worst_input_ap0"] = sample.input;
                    kind["worst_target_status_m"] = solved.desired_status_m;
                    kind["worst_measured_status_m"] = solved.measured_status_m;
                    kind["worst_residual"] = solved.residual;
                }

                increment("stationary", solved.stationary);
                increment("unresolved", !solved.converged && !solved.stationary);

                if (!solved.converged && !solved.stationary) {
                    auto& examples = stats["unresolved_examples"];

                    if (examples.is_null())
                        examples = Json::array();

                    if (examples.size() < 8)
                        examples.push_back({ { "input", sample.input },
                                             { "iterations", solved.iterations },
                                             { "residual", solved.residual },
                                             { "projected_gradient", solved.projected_gradient } });
                }

                const auto floor = calibration->minimum_coordinates();

                increment("below_floor", solved.calibrated_density.red < floor[0]
                                             || solved.calibrated_density.green < floor[1]
                                             || solved.calibrated_density.blue < floor[2]);
                solves[entry.first] = { { "valid", solved.valid },
                                        { "converged", solved.converged },
                                        { "bounded_solver", true },
                                        { "minimum_coordinates", calibration->minimum_coordinates() },
                                        { "stationary", solved.stationary },
                                        { "iterations", solved.iterations },
                                        { "residual", solved.residual },
                                        { "projected_gradient", solved.projected_gradient },
                                        { "desired_status_m", solved.desired_status_m },
                                        { "measured_status_m", solved.measured_status_m } };
            }
        }

        const bool save_trace = sample.row >= 0 || config.value("trace_dense_samples", false);

        if (save_trace)
            traces.push_back(
                { { "kind", sample.kind }, { "input_ap0", sample.input }, { "reference", at }, { "compact", bt } });

        if (save_trace && !solves.empty())
            traces.back()["solver"] = solves;

        if (sample.row < 0)
            continue;

        const int first = sample.column * 520 / sample.columns;
        const int last = (sample.column + 1) * 520 / sample.columns;

        for (int y = sample.row * 24; y < (sample.row + 1) * 24; ++y)
            for (int x = first; x < last; ++x) {
                for (int c = 0; c < 3; ++c) {
                    const auto offset = (y * 520 + x) * 3 + c;

                    reference_ap0[offset] = a.ap0[c];
                    compact_ap0[offset] = b.ap0[c];
                    reference_preview[offset] = std::clamp(a.rec709_gamma24[c], 0.0f, 1.0f);
                    compact_preview[offset] = std::clamp(b.rec709_gamma24[c], 0.0f, 1.0f);
                    difference[offset] = std::min(1.0f,
                                                  4.0f * std::abs(reference_preview[offset] - compact_preview[offset]));
                }
            }
    }

    report["sample_count"] = input.size();
    report["chart_sample_count"] = chart_input.size();

    for (auto& side : solver_residuals) {
        auto& residuals = side.second;
        std::sort(residuals.begin(), residuals.end());
        auto& summary = solver_summary[side.first];
        summary["maximum_absolute_density_residual"] = residuals.back();

        for (const auto& quantile :
             { std::make_pair("p50", .5), std::make_pair("p95", .95), std::make_pair("p99", .99) })
            summary["absolute_density_residual_quantiles"][quantile.first]
                = residuals[static_cast<std::size_t>(std::ceil(quantile.second * (residuals.size() - 1)))];
    }

    if (!solver_summary.empty())
        report["solver_summary"] = solver_summary;

    report["reference_render_ms"] = reference_render_ms;
    report["compact_render_ms"] = compact_render_ms;
    report["timing_scope"]
        = "native CPU probes; identical workload for prepared/native comparisons; image I/O excluded from timings";

    const int repetitions = config.value("benchmark_repetitions", 0);

    if (repetitions < 0 || repetitions > 101)
        throw std::runtime_error("invalid benchmark repetitions");

    if (repetitions) {
        std::vector<double> reference_times, candidate_times;

        volatile float checksum = 0;

        const auto measure = [&](FilmPipeline& pipeline) {
            const auto start = Clock::now();

            for (const auto& sample : input) {
                const auto result = pipeline.process(sample.input);

                if (!result.valid)
                    throw std::runtime_error("invalid benchmark output");

                checksum = checksum + result.ap0[0];
            }

            return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        };

        for (int repeat = 0; repeat < repetitions; ++repeat) {
            if (repeat % 2) {
                candidate_times.push_back(measure(compact));
                reference_times.push_back(measure(baseline));
            }
            else {
                reference_times.push_back(measure(baseline));
                candidate_times.push_back(measure(compact));
            }
        }

        const auto median = [](std::vector<double> values) {
            std::sort(values.begin(), values.end());

            return values[values.size() / 2];
        };

        report["benchmark"] = {
            { "reference_ms", reference_times },
            { "candidate_ms", candidate_times },
            { "reference_median_ms", median(reference_times) },
            { "candidate_median_ms", median(candidate_times) },
            { "speedup", median(reference_times) / median(candidate_times) },
            { "scope", "warm direct CPU probes, alternating order; excludes initialization, image I/O, grain and MTF" }
        };
    }

    report["reversal_coordinate_summary"] = { { "projected_count", reversal_projected_samples.size() },
                                              { "maximum_model_residual", reversal_maximum_residual },
                                              { "projected_samples", reversal_projected_samples } };

    report["print_coordinate_summary"] = { { "projected_count", print_projection_count },
                                           { "maximum_model_residual", print_maximum_model_residual },
                                           { "projected_samples", print_projected_samples } };

    report["stages"] = Json::object();

    for (const auto& metric : metrics)
        report["stages"][metric.first] = metric.second.json();

    report["status"] = "native_comparison";

    if (config.value("require_exact", false)) {
        bool exact = true;

        for (const auto& metric : metrics)
            exact &= metric.second.maximum == 0;

        report["status"] = exact ? "prepared_exact_pass" : "prepared_exact_fail";
    }

    const auto path = [&](const std::string& suffix) { return directory / (id + suffix); };

    const std::string reference_suffix = compact_reference ? "-reference" : "-reference";

    write_image(path(reference_suffix + ".exr"), reference_ap0, true);
    write_image(path("-compact.exr"), compact_ap0, true);
    write_image(path(reference_suffix + ".png"), reference_preview, false);
    write_image(path("-compact.png"), compact_preview, false);
    write_image(path("-preview-difference-x4.png"), difference, false);
    std::ofstream(path("-traces.json")) << traces.dump(2) << '\n';
    report["images"] = { { "reference", id + reference_suffix + ".png" },
                         { "compact", id + "-compact.png" },
                         { "preview_difference_x4", id + "-preview-difference-x4.png" },
                         { "reference_ap0", id + reference_suffix + ".exr" },
                         { "compact_ap0", id + "-compact.exr" } };

    report["traces"] = id + "-traces.json";

    return report;
}
}  // namespace

int
main(int argc, char** argv)
{
    try {
        if (argc != 3)
            throw std::runtime_error("usage: filmviz_profile_compare config.json output-directory");

        std::ifstream source(argv[1]);

        if (!source)
            throw std::runtime_error("could not open comparison configuration");

        const Json config = Json::parse(source);
        const std::filesystem::path directory(argv[2]);

        std::filesystem::create_directories(directory);

        const auto input = samples();
        Json reports = Json::array();
        bool failed = false;

        for (const auto& item : config.at("cases")) {
            try {
                Json report = compare(item, directory, input);
                const std::string status = report.at("status");

                failed |= status == "blocked" || status == "legacy_control_fail" || status == "prepared_exact_fail";

                std::cout << item.at("id") << ": " << status << '\n';

                reports.push_back(std::move(report));
            } catch (const std::exception& e) {
                failed = true;
                reports.push_back({ { "id", item.at("id") }, { "status", "failed" }, { "error", e.what() } });

                std::cerr << item.at("id") << ": " << e.what() << '\n';
            }
        }

        std::ofstream(directory / "comparisons.json")
            << Json({ { "cases", reports },
                      { "scope", "CPU diagnostic; synthetic AP0 samples; no source approval or production cutover" } })
                   .dump(2)
            << '\n';

        return failed ? 1 : 0;
    } catch (const std::exception& e) {
        std::cerr << "pipeline comparison failed: " << e.what() << '\n';

        return 1;
    }
}
