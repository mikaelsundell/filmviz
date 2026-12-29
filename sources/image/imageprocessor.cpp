// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "imageprocessor.h"

#include "filmpipeline.h"
#include "granularitymodel.h"
#include "halationmodel.h"
#include "lut3d.h"
#include "negativeprofile.h"
#include "printprofile.h"
#include "spatialresponsemodel.h"
#include "threading.h"

#include <OpenImageIO/imagebuf.h>
#include <OpenImageIO/imageio.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <limits>
#include <mutex>
#include <thread>
#include <vector>

using namespace OIIO;

namespace {

using GrainSample = FilmPipeline::GrainResponse;

GrainSample
sample_field(const std::vector<GrainSample>& values, int size, const Lut3D::RGB& input)
{
    GrainSample result = { { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f } };
    const float scale = static_cast<float>(size - 1);
    float coordinate[3];
    int lower[3];
    float fraction[3];

    for (int i = 0; i < 3; ++i) {
        coordinate[i] = std::clamp(input[i], 0.0f, 1.0f) * scale;
        lower[i] = std::min(size - 2, static_cast<int>(std::floor(coordinate[i])));
        fraction[i] = coordinate[i] - static_cast<float>(lower[i]);
    }

    for (int db = 0; db < 2; ++db) {
        for (int dg = 0; dg < 2; ++dg) {
            for (int dr = 0; dr < 2; ++dr) {
                const float weight = (dr ? fraction[0] : 1.0f - fraction[0]) * (dg ? fraction[1] : 1.0f - fraction[1])
                                     * (db ? fraction[2] : 1.0f - fraction[2]);

                const int r = lower[0] + dr;
                const int g = lower[1] + dg;
                const int b = lower[2] + db;
                const std::size_t index = static_cast<std::size_t>((b * size + g) * size + r);

                for (int channel = 0; channel < 24; ++channel) {
                    result[channel] += weight * values[index][channel];
                }
            }
        }
    }

    return result;
}

float
to_linear(float value, ImageProcessor::Output output)
{
    return output == ImageProcessor::Output::Rec709Gamma24 ? std::pow(std::max(0.0f, value), 2.4f) : value;
}

float
from_linear(float value, ImageProcessor::Output output)
{
    return output == ImageProcessor::Output::Rec709Gamma24 ? std::pow(std::max(0.0f, value), 1.0f / 2.4f) : value;
}

// The pipeline stays floating point to the file boundary; nothing is clamped
// on the way. Linear AP0 is written as floating point where the format holds
// it: half in OpenEXR (as SMPTE ST 2065-4 specifies for ACES2065-1), 32-bit
// float in TIFF and PFM. Display-encoded outputs, and formats without float,
// are written as 16-bit integers; OpenImageIO clamps to the 0..1 code range
// and rounds when it converts.
TypeDesc
output_type(const std::string& filename, ImageProcessor::Output output)
{
    if (output != ImageProcessor::Output::AP0Linear)
        return TypeDesc::UINT16;

    std::string extension = std::filesystem::path(filename).extension().string();

    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    if (extension == ".exr")
        return TypeDesc::HALF;
    if (extension == ".tif" || extension == ".tiff" || extension == ".pfm")
        return TypeDesc::FLOAT;

    return TypeDesc::UINT16;
}

// E[exp(clamp(X, -2, 2))], X ~ N(0, variance). Normalize the
// bounded multiplier itself, so the extrapolation guard cannot add a DC bias.
double
bounded_gain_mean(double variance)
{
    if (variance <= 0.0)
        return 1.0;

    if (variance < 0.04)
        return std::exp(0.5 * variance);  // tails beyond ten sigma

    const double sigma = std::sqrt(variance);
    const auto cdf = [](double z) { return 0.5 * std::erfc(-z / std::sqrt(2.0)); };

    const double tails = (std::exp(-2.0) + std::exp(2.0)) * cdf(-2.0 / sigma);

    if (variance <= 16.0)
        return tails + std::exp(0.5 * variance) * (cdf((2.0 - variance) / sigma) - cdf((-2.0 - variance) / sigma));
    // Broad distributions: integrate the smooth bounded interior directly to
    // avoid overflow/cancellation in exp(variance/2) times two tiny CDFs.
    double integral = 0.0;
    constexpr int intervals = 32;
    constexpr double step = 4.0 / intervals;

    for (int i = 0; i <= intervals; ++i) {
        const double x = -2.0 + i * step;
        const int weight = (i == 0 || i == intervals) ? 1 : (i % 2 ? 4 : 2);

        integral += weight * std::exp(x - x * x / (2.0 * variance));
    }

    return tails + integral * step / (3.0 * sigma * std::sqrt(6.283185307179586));
}


}  // namespace

std::array<float, 3>
ImageProcessor::mix_grain_chroma(const std::array<float, 3>& density_noise, float chroma)
{
    constexpr std::array<float, 3> luma = { { 0.2126f, 0.7152f, 0.0722f } };

    const float neutral = luma[0] * density_noise[0] + luma[1] * density_noise[1] + luma[2] * density_noise[2];

    std::array<float, 3> result;

    for (int channel = 0; channel < 3; ++channel) {
        result[channel] = neutral + chroma * (density_noise[channel] - neutral);
    }

    return result;
}

std::array<float, 6>
ImageProcessor::grain_residuals(const std::array<float, 24>& response, const std::array<float, 3>& linear,
                                const GranularityModel::Texture& texture, std::uint32_t seed, int x, int y,
                                float negative_strength, float print_strength)
{
    std::array<float, 6> residual = {};
    const float strengths[2] = { negative_strength, print_strength };

    for (int stage = 0; stage < 2; ++stage) {
        if (strengths[stage] <= 0.0f)
            continue;

        const double texture_variance = GranularityModel::spatial_variance(x, y, texture, stage);
        std::array<float, 3> noise;

        for (int record = 0; record < 3; ++record)
            noise[record] = strengths[stage] * GranularityModel::spatial_sample(seed, x, y, stage, record, texture);

        for (int output = 0; output < 3; ++output) {
            float log_gain = 0.0f;
            double coefficient_sum = 0.0, coefficient_square_sum = 0.0;

            for (int record = 0; record < 3; ++record) {
                const float coefficient = response[6 + stage * 9 + output * 3 + record];

                log_gain += coefficient * noise[record];
                coefficient_sum += coefficient;
                coefficient_square_sum += static_cast<double>(coefficient) * coefficient;
            }
            // Records share 81% of their variance. Cross terms matter when
            // downstream response coefficients differ in magnitude or sign.
            const double variance = texture_variance * strengths[stage] * strengths[stage]
                                    * (0.81 * coefficient_sum * coefficient_sum + 0.19 * coefficient_square_sum);
            // Bound local-Jacobian extrapolation at clipped/gamut-boundary LUT cells.
            residual[stage * 3 + output] = std::max(0.0f, linear[output])
                                           * static_cast<float>(
                                               std::expm1(static_cast<double>(std::clamp(log_gain, -2.0f, 2.0f))
                                                          - std::log(bounded_gain_mean(variance))));
        }
    }

    return residual;
}

std::array<float, 3>
ImageProcessor::composite_grain(const std::array<float, 3>& linear, const std::array<float, 3>& residual, float chroma,
                                bool tonal_enabled, float shadows, float midtones, float highlights, Output output)
{
    std::array<float, 3> relative;

    for (int c = 0; c < 3; ++c)
        relative[c] = residual[c] / std::max(1e-6f, linear[c]);

    if (chroma != 1.0f) {
        const auto weights = output == Output::Rec709Gamma24
                                 ? std::array<float, 3>{ { 0.2126f, 0.7152f, 0.0722f } }
                                 : std::array<float, 3>{ { 0.34396645f, 0.72816610f, -0.07213255f } };
        float luminance = 0.0f;

        for (int c = 0; c < 3; ++c)
            luminance += weights[c] * linear[c];

        if (luminance > 1e-6f) {
            // Project the same absolute residual used at chroma one onto
            // luminance. Averaging relative gains reweights dark channels.
            relative = mix_grain_chroma(relative, 1.0f);
            float luminance_noise = 0.0f;

            for (int c = 0; c < 3; ++c)
                luminance_noise += (weights[c] * linear[c]) * relative[c];

            const float neutral = luminance_noise / luminance;

            for (float& channel : relative)
                channel = neutral + chroma * (channel - neutral);
        }
        else {
            relative = mix_grain_chroma(relative, chroma);
        }
    }
    else {
        relative = mix_grain_chroma(relative, chroma);
    }

    const float visibility = grain_visibility(linear, tonal_enabled, shadows, midtones, highlights);
    std::array<float, 3> result;

    for (int c = 0; c < 3; ++c)
        result[c] = linear[c] * (1.0f + visibility * relative[c]);

    return result;
}

float
ImageProcessor::grain_visibility(const std::array<float, 3>& linear, bool enabled, float shadows, float midtones,
                                 float highlights)
{
    if (!enabled)
        return 1.0f;
    // Use the noise-free working-RGB maximum, not the noisy sample, so the
    // trim cannot rectify the noise or select faces/edges. This is deliberately
    // a working-space look convention, not physical film density or luminance.
    const float peak = std::max({ 0.0f, linear[0], linear[1], linear[2] });
    const float t = std::clamp((peak - 0.12f) / (0.65f - 0.12f), 0.0f, 1.0f);
    const float highlight = t * t * (3.0f - 2.0f * t);
    const float u = std::clamp(peak / 0.12f, 0.0f, 1.0f);
    const float shadow = 1.0f - u * u * (3.0f - 2.0f * u);

    return (0.80f - 0.45f * highlight)
           * (shadow * shadows + (1.0f - shadow - highlight) * midtones + highlight * highlights);
}

bool
ImageProcessor::process(const std::string& input_filename, const std::string& output_filename,
                        const FilmPipeline& pipeline, const InputTransform& input_transform, const Settings& requested,
                        const Progress& progress, const Cancel& cancel)
{
    error_.clear();
    Settings settings = requested;
    const int adx_bits = OutputTransform::negative_adx_bits(settings.output, pipeline.settings().resources_directory);
    if (adx_bits != pipeline.settings().negative_adx_bits) {
        error_ = "ADX image output requires the developed-negative pipeline";
        return false;
    }
    if (adx_bits) {
        auto extension = std::filesystem::path(output_filename).extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
                       [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        if (extension != ".tif" && extension != ".tiff") {
            error_ = "ADX image output requires a 16-bit TIFF (.tif or .tiff)";
            return false;
        }
        settings.use_lut_acceleration = false;
        settings.negative_grain_strength = settings.print_grain_strength = 0.0f;
        settings.negative_mtf_amount = settings.print_mtf_amount = 0.0f;
        settings.halation_strength = 0.0f;
    }



    for (float gain : { settings.grain_shadows, settings.grain_midtones, settings.grain_highlights }) {
        if (!std::isfinite(gain) || gain < 0.0f || gain > 2.0f) {
            error_ = "grain tonal multipliers must be finite and in 0..2";

            return false;
        }
    }

    HalationModel::Settings halation_validation_settings;

    halation_validation_settings.strength = settings.halation_strength;
    halation_validation_settings.radius_pixels = settings.halation_radius_pixels;
    halation_validation_settings.threshold = settings.halation_threshold;

    if (!pipeline.valid() || settings.lut_size < 2 || !std::isfinite(settings.negative_grain_strength)
        || !std::isfinite(settings.print_grain_strength) || !std::isfinite(settings.grain_chroma)
        || settings.negative_grain_strength < 0.0f || settings.print_grain_strength < 0.0f
        || !std::isfinite(settings.grain_size_pixels) || settings.grain_size_pixels <= 0.0f
        || settings.grain_chroma < 0.0f || !FilmFormatCatalog::find(settings.film_format)
        || !std::isfinite(settings.image_width_mm) || settings.image_width_mm <= 0.0f
        || !std::isfinite(settings.negative_mtf_amount) || settings.negative_mtf_amount < 0.0f
        || settings.negative_mtf_amount > 2.0f || !std::isfinite(settings.print_mtf_amount)
        || settings.print_mtf_amount < 0.0f || settings.print_mtf_amount > 2.0f
        || !HalationModel::valid_settings(halation_validation_settings)) {
        error_ = "invalid image-processing settings";

        return false;
    }

    if ((settings.negative_mtf_amount > 0 && !pipeline.mtf_available(false))
        || (settings.print_mtf_amount > 0 && pipeline.settings().print_profile != "none"
            && !pipeline.mtf_available(true))) {
        error_ = "Requested MTF is not measured for this stock; CTF is not substituted";
        return false;
    }

    if ((settings.negative_grain_strength > 0 && !pipeline.grain_available(false))
        || (settings.print_grain_strength > 0 && pipeline.settings().print_profile != "none"
            && !pipeline.grain_available(true))) {
        error_ = "Requested grain has no assigned measurements for this stock; disable that grain stage";

        return false;
    }

    const bool use_grain = settings.negative_grain_strength > 0.0f || settings.print_grain_strength > 0.0f;
    const int size = settings.lut_size;
    const bool halation_enabled = settings.halation_strength > 0.0f && settings.halation_radius_pixels > 0.0f;

    if (!settings.use_lut_acceleration
        && (halation_enabled || settings.negative_grain_strength > 0.0f || settings.print_grain_strength > 0.0f)) {
        error_ = "direct spectral mode requires grain and halation to be disabled";

        return false;
    }

    const std::size_t field_size = static_cast<std::size_t>(size * size * size);
    std::vector<GrainSample> grain_field(field_size);
    Lut3D lut;
    Lut3D negative_exposure_lut;
    std::atomic<bool> cancel_requested(false);

    const auto cancelled = [&]() {
        if (cancel_requested.load(std::memory_order_relaxed)) {
            return true;
        }

        if (cancel && cancel()) {
            cancel_requested.store(true, std::memory_order_relaxed);

            return true;
        }

        return false;
    };

    if (settings.use_lut_acceleration && !halation_enabled) {
        const bool generated = lut.generate(
            size,
            [&](const Lut3D::RGB& lookup_input, Lut3D::RGB& output) {
                if (cancel_requested.load(std::memory_order_relaxed)) {
                    return false;
                }

                const FilmPipeline::Result result = pipeline.process(input_transform.to_ap0(lookup_input));

                if (!result.valid) {
                    return false;
                }

                output = adx_bits ? result.negative_adx
                               : settings.output == Output::Rec709Gamma24 ? result.rec709_gamma24 : result.ap0;

                const int r = static_cast<int>(std::lround(lookup_input[0] * (size - 1)));
                const int g = static_cast<int>(std::lround(lookup_input[1] * (size - 1)));
                const int b = static_cast<int>(std::lround(lookup_input[2] * (size - 1)));
                const std::size_t index = static_cast<std::size_t>((b * size + g) * size + r);

                if (use_grain
                    && !pipeline.grain_response(result, settings.output == Output::Rec709Gamma24, grain_field[index]))
                    return false;

                return true;
            },
            [&](int completed, int total) {
                if (cancelled()) {
                    return;
                }

                if (progress) {
                    progress("LUT creation", completed, total);
                }
            });

        if (!generated) {
            error_ = cancel_requested.load(std::memory_order_relaxed) ? "image processing cancelled"
                                                                      : "could not generate image-processing LUT";

            return false;
        }
    }
    else if (settings.use_lut_acceleration) {
        const bool generated = negative_exposure_lut.generate(
            size,
            [&](const Lut3D::RGB& lookup_input, Lut3D::RGB& output) {
                if (cancel_requested.load(std::memory_order_relaxed)) {
                    return false;
                }

                FilmExposure exposure;

                if (!pipeline.negative_exposure(input_transform.to_ap0(lookup_input), exposure)) {
                    return false;
                }

                output = { { exposure.red, exposure.green, exposure.blue } };

                return true;
            },
            [&](int completed, int total) {
                if (cancelled()) {
                    return;
                }

                if (progress) {
                    progress("Negative exposure LUT", completed, total);
                }
            });

        if (!generated) {
            error_ = cancel_requested.load(std::memory_order_relaxed) ? "image processing cancelled"
                                                                      : "could not generate negative-exposure LUT";

            return false;
        }
    }

    if (cancelled()) {
        error_ = "image processing cancelled";

        return false;
    }

    ImageBuf input_image(input_filename);

    if (!input_image.read(0, 0, true, TypeDesc::FLOAT)) {
        error_ = "could not read input image: " + input_image.geterror();

        return false;
    }

    const ImageSpec& input_spec = input_image.spec();
    const float grain_size = GranularityModel::grain_size_pixels(settings.grain_size_pixels, input_spec.width,
                                                                 settings.image_width_mm);

    if (input_spec.nchannels < 3) {
        error_ = "input image must contain at least three channels";

        return false;
    }

    const std::size_t pixel_count = static_cast<std::size_t>(input_spec.width)
                                    * static_cast<std::size_t>(input_spec.height);

    std::vector<float> input_pixels(pixel_count * static_cast<std::size_t>(input_spec.nchannels));
    std::vector<float> output_pixels(pixel_count * 3u, 0.0f);
    std::vector<float> negative_residual(use_grain ? pixel_count * 3u : 0u, 0.0f);
    std::vector<float> print_residual(use_grain ? pixel_count * 3u : 0u, 0.0f);
    const auto grain_texture = GranularityModel::texture(grain_size, static_cast<float>(input_spec.width)
                                                                         / settings.image_width_mm);

    if (!input_image.get_pixels(input_image.roi(), TypeDesc::FLOAT, input_pixels.data())) {
        error_ = "could not read input pixels: " + input_image.geterror();

        return false;
    }

    std::vector<float> scene_ap0_pixels;
    std::vector<FilmExposure> negative_exposure_pixels;

    if (halation_enabled) {
        scene_ap0_pixels.assign(pixel_count * 3u, 0.0f);

        negative_exposure_pixels.assign(pixel_count, FilmExposure());

        if (progress) {
            progress("Halation exposure", 0, input_spec.height);
        }

        std::atomic<int> exposure_next_row(0);
        std::atomic<int> exposure_completed_rows(0);
        std::mutex exposure_progress_mutex;
        const int exposure_worker_count = FilmvizThreading::effective_thread_count(input_spec.height);
        std::vector<std::thread> exposure_workers;

        exposure_workers.reserve(static_cast<std::size_t>(exposure_worker_count));

        for (int worker = 0; worker < exposure_worker_count; ++worker) {
            exposure_workers.emplace_back([&]() {
                while (!cancelled()) {
                    const int y = exposure_next_row.fetch_add(1, std::memory_order_relaxed);

                    if (y >= input_spec.height) {
                        break;
                    }

                    for (int x = 0; x < input_spec.width; ++x) {
                        const std::size_t pixel = static_cast<std::size_t>(y)
                                                      * static_cast<std::size_t>(input_spec.width)
                                                  + static_cast<std::size_t>(x);

                        const std::size_t input_offset = pixel * static_cast<std::size_t>(input_spec.nchannels);

                        const Lut3D::RGB encoded = { { input_pixels[input_offset + 0], input_pixels[input_offset + 1],
                                                       input_pixels[input_offset + 2] } };

                        const std::array<float, 3> ap0 = input_transform.to_ap0(encoded);

                        scene_ap0_pixels[pixel * 3u + 0] = ap0[0];
                        scene_ap0_pixels[pixel * 3u + 1] = ap0[1];
                        scene_ap0_pixels[pixel * 3u + 2] = ap0[2];

                        const Lut3D::RGB exposure = negative_exposure_lut.sample_tetrahedral(encoded);

                        negative_exposure_pixels[pixel] = { exposure[0], exposure[1], exposure[2] };
                    }

                    const int finished = exposure_completed_rows.fetch_add(1, std::memory_order_relaxed) + 1;

                    if (progress) {
                        const std::lock_guard<std::mutex> lock(exposure_progress_mutex);
                        progress("Halation exposure", finished, input_spec.height);
                    }
                }
            });
        }

        for (std::thread& worker : exposure_workers) {
            worker.join();
        }

        if (cancelled()) {
            error_ = "image processing cancelled";

            return false;
        }

        HalationModel::Settings halation_settings;

        halation_settings.strength = settings.halation_strength;
        halation_settings.radius_pixels = settings.halation_radius_pixels;
        halation_settings.threshold = settings.halation_threshold;

        if (!HalationModel::apply(negative_exposure_pixels, scene_ap0_pixels, input_spec.width, input_spec.height,
                                  halation_settings, cancel, [&](int completed, int total) {
                                      if (progress) {
                                          progress("Halation scatter", completed, total);
                                      }
                                  })) {
            error_ = cancelled() ? "image processing cancelled" : "halation processing failed";

            return false;
        }

        if (cancelled()) {
            error_ = "image processing cancelled";

            return false;
        }

        std::array<float, 3> log_min = { { std::numeric_limits<float>::infinity(),
                                           std::numeric_limits<float>::infinity(),
                                           std::numeric_limits<float>::infinity() } };

        std::array<float, 3> log_max = { { -std::numeric_limits<float>::infinity(),
                                           -std::numeric_limits<float>::infinity(),
                                           -std::numeric_limits<float>::infinity() } };

        for (const FilmExposure& exposure : negative_exposure_pixels) {
            const float values[3] = { exposure.red, exposure.green, exposure.blue };

            for (int channel = 0; channel < 3; ++channel) {
                const float log_value = std::log10(std::max(values[channel], 1e-20f));

                log_min[channel] = std::min(log_min[channel], log_value);

                log_max[channel] = std::max(log_max[channel], log_value);
            }
        }

        constexpr float log_padding = 0.02f;

        for (int channel = 0; channel < 3; ++channel) {
            if (!std::isfinite(log_min[channel]) || !std::isfinite(log_max[channel])) {
                error_ = "invalid negative exposure range after halation";

                return false;
            }

            if (log_max[channel] - log_min[channel] < 1e-4f) {
                const float center = 0.5f * (log_min[channel] + log_max[channel]);

                log_min[channel] = center - 0.05f;
                log_max[channel] = center + 0.05f;
            }
            else {
                log_min[channel] -= log_padding;
                log_max[channel] += log_padding;
            }
        }

        lut = Lut3D();
        grain_field.assign(field_size, GrainSample());

        const bool generated = lut.generate(
            size,
            [&](const Lut3D::RGB& lookup_input, Lut3D::RGB& output) {
                if (cancel_requested.load(std::memory_order_relaxed)) {
                    return false;
                }

                FilmExposure exposure;
                float* channels[3] = { &exposure.red, &exposure.green, &exposure.blue };

                for (int channel = 0; channel < 3; ++channel) {
                    const float log_value = log_min[channel]
                                            + lookup_input[channel] * (log_max[channel] - log_min[channel]);

                    *channels[channel] = std::pow(10.0f, log_value);
                }

                const FilmPipeline::Result result = pipeline.process_negative_exposure(exposure);

                if (!result.valid) {
                    return false;
                }

                output = adx_bits ? result.negative_adx
                               : settings.output == Output::Rec709Gamma24 ? result.rec709_gamma24 : result.ap0;

                const int r = static_cast<int>(std::lround(lookup_input[0] * (size - 1)));
                const int g = static_cast<int>(std::lround(lookup_input[1] * (size - 1)));
                const int b = static_cast<int>(std::lround(lookup_input[2] * (size - 1)));
                const std::size_t index = static_cast<std::size_t>((b * size + g) * size + r);

                if (use_grain
                    && !pipeline.grain_response(result, settings.output == Output::Rec709Gamma24, grain_field[index]))
                    return false;

                return true;
            },
            [&](int completed, int total) {
                if (cancelled()) {
                    return;
                }

                if (progress) {
                    progress("Halation development LUT", completed, total);
                }
            });

        if (!generated) {
            error_ = cancel_requested.load(std::memory_order_relaxed) ? "image processing cancelled"
                                                                      : "could not generate halation development LUT";

            return false;
        }

        if (cancelled()) {
            error_ = "image processing cancelled";

            return false;
        }

        // Re-map the modified negative exposure into the normalized domain of
        // the second LUT. From this point onward the normal fast image path is
        // used; no full spectral evaluation occurs per image pixel.
        scene_ap0_pixels.clear();
        scene_ap0_pixels.shrink_to_fit();

        for (FilmExposure& exposure : negative_exposure_pixels) {
            float* channels[3] = { &exposure.red, &exposure.green, &exposure.blue };

            for (int channel = 0; channel < 3; ++channel) {
                const float log_value = std::log10(std::max(*channels[channel], 1e-20f));

                *channels[channel] = std::clamp((log_value - log_min[channel]) / (log_max[channel] - log_min[channel]),
                                                0.0f, 1.0f);
            }
        }
    }

    if (progress) {
        progress("Image conversion", 0, input_spec.height);
    }

    std::atomic<int> next_row(0);
    std::atomic<int> completed_rows(0);
    std::atomic<bool> processing_failed(false);
    std::mutex progress_mutex;
    const int worker_count = FilmvizThreading::effective_thread_count(input_spec.height);
    std::vector<std::thread> workers;

    workers.reserve(static_cast<std::size_t>(worker_count));

    for (int worker = 0; worker < worker_count; ++worker) {
        workers.emplace_back([&]() {
            while (!cancel_requested.load(std::memory_order_relaxed)) {
                const int y = next_row.fetch_add(1, std::memory_order_relaxed);

                if (y >= input_spec.height) {
                    break;
                }

                for (int x = 0; x < input_spec.width; ++x) {
                    const std::size_t pixel = static_cast<std::size_t>(y) * static_cast<std::size_t>(input_spec.width)
                                              + static_cast<std::size_t>(x);
                    const std::size_t input_offset = pixel * static_cast<std::size_t>(input_spec.nchannels);

                    if (!settings.use_lut_acceleration) {
                        const Lut3D::RGB encoded = { { input_pixels[input_offset + 0], input_pixels[input_offset + 1],
                                                       input_pixels[input_offset + 2] } };

                        const FilmPipeline::Result direct = pipeline.process(input_transform.to_ap0(encoded));

                        if (!direct.valid) {
                            processing_failed.store(true, std::memory_order_relaxed);
                            cancel_requested.store(true, std::memory_order_relaxed);
                            break;
                        }

                        const Lut3D::RGB converted = adx_bits ? direct.negative_adx
                                                       : settings.output == Output::Rec709Gamma24 ? direct.rec709_gamma24
                                                                                                 : direct.ap0;

                        for (int channel = 0; channel < 3; ++channel) {
                            output_pixels[pixel * 3u + channel] = converted[channel];
                        }

                        continue;
                    }

                    Lut3D::RGB lookup_input;

                    if (halation_enabled) {
                        const FilmExposure& normalized = negative_exposure_pixels[pixel];

                        lookup_input = { { normalized.red, normalized.green, normalized.blue } };
                    }
                    else {
                        lookup_input = { { input_pixels[input_offset + 0], input_pixels[input_offset + 1],
                                           input_pixels[input_offset + 2] } };
                    }

                    const Lut3D::RGB converted = lut.sample_tetrahedral(lookup_input);

                    std::array<float, 3> linear;
                    for (int channel = 0; channel < 3; ++channel) {
                        linear[channel] = to_linear(converted[channel], settings.output);
                        output_pixels[pixel * 3u + channel] = converted[channel];
                    }
                    if (use_grain) {
                        const auto response = sample_field(grain_field, size, lookup_input);
                        const auto residual = grain_residuals(response, linear, grain_texture, settings.grain_seed, x,
                                                              y, settings.negative_grain_strength,
                                                              settings.print_grain_strength);
                        for (int channel = 0; channel < 3; ++channel) {
                            negative_residual[pixel * 3u + channel] = residual[channel];
                            print_residual[pixel * 3u + channel] = residual[channel + 3];
                        }
                    }
                }

                const int finished = completed_rows.fetch_add(1, std::memory_order_relaxed) + 1;

                {
                    const std::lock_guard<std::mutex> lock(progress_mutex);

                    if (cancelled()) {
                        break;
                    }

                    if (progress) {
                        progress("Image conversion", finished, input_spec.height);
                    }
                }
            }
        });
    }

    for (std::thread& worker : workers) {
        worker.join();
    }

    if (cancel_requested.load(std::memory_order_relaxed)) {
        error_ = "image processing cancelled";

        return false;
    }

    if (processing_failed.load(std::memory_order_relaxed)) {
        error_ = "spectral evaluation failed during image processing";

        return false;
    }

    const float print_mtf_amount = pipeline.settings().print_profile == "none" ? 0.0f : settings.print_mtf_amount;

    if (settings.negative_mtf_amount > 0.0f || print_mtf_amount > 0.0f) {
        SpatialResponseModel spatial_response;

        if (!pipeline.spatial_response(spatial_response)) {
            error_ = "could not initialize native MTF response";

            return false;
        }

        SpatialResponseModel::Settings spatial_settings;

        spatial_settings.image_width_mm = settings.image_width_mm;
        spatial_settings.negative_amount = settings.negative_mtf_amount;
        spatial_settings.print_amount = print_mtf_amount;
        spatial_settings.gamma24_encoded = settings.output == Output::Rec709Gamma24;
        spatial_settings.clamp_output = false;

        if (progress) {
            progress("Measured MTF", 0, 1);
        }

        if (!spatial_response.apply(output_pixels, input_spec.width, input_spec.height, spatial_settings, cancel)) {
            error_ = cancelled() ? "image processing cancelled" : "measured MTF processing failed";

            return false;
        }

        if (use_grain && print_mtf_amount > 0.0f) {
            // Negative grain is introduced after the negative's image MTF;
            // only the downstream print response filters its signed residual.
            spatial_settings.negative_amount = 0.0f;
            spatial_settings.gamma24_encoded = false;
            spatial_settings.clamp_output = false;

            if (!spatial_response.apply(negative_residual, input_spec.width, input_spec.height, spatial_settings,
                                        cancel)) {
                error_ = cancelled() ? "image processing cancelled" : "negative grain filtering failed";

                return false;
            }
        }

        if (progress) {
            progress("Measured MTF", 1, 1);
        }
    }

    if (use_grain) {
        for (std::size_t pixel = 0; pixel < pixel_count; ++pixel) {
            if (pixel % static_cast<std::size_t>(input_spec.width) == 0 && cancelled()) {
                error_ = "image processing cancelled";

                return false;
            }

            std::array<float, 3> linear, residual;

            for (int c = 0; c < 3; ++c) {
                linear[c] = to_linear(output_pixels[pixel * 3u + c], settings.output);
                residual[c] = negative_residual[pixel * 3u + c] + print_residual[pixel * 3u + c];
            }

            const auto grained = composite_grain(linear, residual, settings.grain_chroma, settings.grain_tonal_enabled,
                                                 settings.grain_shadows, settings.grain_midtones,
                                                 settings.grain_highlights, settings.output);

            for (int c = 0; c < 3; ++c)
                output_pixels[pixel * 3u + c] = from_linear(grained[c], settings.output);
        }
    }

    if (static_cast<int>(settings.output) > 1 && !adx_bits) {
        try {
            OutputTransform(settings.output, pipeline.settings().resources_directory)
                .apply(output_pixels.data(), input_spec.width, input_spec.height, 3,
                       input_spec.width * 3 * sizeof(float));
        } catch (const std::exception& exception) {
            error_ = exception.what();

            return false;
        }
    }

    const std::filesystem::path output_path(output_filename);
    std::error_code filesystem_error;

    if (!output_path.parent_path().empty()) {
        std::filesystem::create_directories(output_path.parent_path(), filesystem_error);
    }

    if (filesystem_error) {
        error_ = "could not create output directory";

        return false;
    }

    ImageSpec output_spec(input_spec.width, input_spec.height, 3, adx_bits ? TypeDesc::UINT16 : output_type(output_filename, settings.output));

    output_spec.x = input_spec.x;
    output_spec.y = input_spec.y;
    output_spec.channelnames = { "R", "G", "B" };
    output_spec.attribute("oiio:ColorSpace", settings.output == Output::AP0Linear ? std::string("ACES2065-1")
                                             : settings.output == Output::Rec709Gamma24
                                                 ? std::string("Rec.709 Gamma 2.4")
                                                 : OutputTransform::profiles(pipeline.settings().resources_directory)
                                                       .at(static_cast<std::size_t>(settings.output)));
    output_spec.attribute("filmviz:negative_grain_strength", settings.negative_grain_strength);
    output_spec.attribute("filmviz:print_grain_strength", settings.print_grain_strength);
    output_spec.attribute("filmviz:grain_model", "aperture-integrated-density-response-v2");
    output_spec.attribute("filmviz:grain_scale", settings.grain_size_pixels);
    output_spec.attribute("filmviz:grain_seed", static_cast<int>(settings.grain_seed));
    output_spec.attribute("filmviz:grain_chroma", settings.grain_chroma);
    output_spec.attribute("filmviz:grain_tonal_enabled", static_cast<int>(settings.grain_tonal_enabled));
    output_spec.attribute("filmviz:grain_shadows", settings.grain_shadows);
    output_spec.attribute("filmviz:grain_midtones", settings.grain_midtones);
    output_spec.attribute("filmviz:grain_highlights", settings.grain_highlights);
    output_spec.attribute("filmviz:film_format", settings.film_format);
    output_spec.attribute("filmviz:image_width_mm", settings.image_width_mm);
    output_spec.attribute("filmviz:negative_mtf_amount", settings.negative_mtf_amount);
    output_spec.attribute("filmviz:print_mtf_amount", print_mtf_amount);
    output_spec.attribute("filmviz:halation_strength", settings.halation_strength);
    output_spec.attribute("filmviz:halation_radius_pixels", settings.halation_radius_pixels);
    output_spec.attribute("filmviz:halation_threshold", settings.halation_threshold);
    output_spec.attribute("compression", "zip");

    ImageBuf output_image(output_filename, output_spec);

    if (!output_image.set_pixels(output_image.roi(), TypeDesc::FLOAT, output_pixels.data())
        || !output_image.write(output_filename)) {
        error_ = "could not write output image: " + output_image.geterror();

        return false;
    }

    return true;
}

const std::string&
ImageProcessor::error() const
{
    return error_;
}
