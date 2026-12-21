// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file lensmodel.h
 * @brief Applies empirical image-field lens controls to scene-linear AP0 images.
 */

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

/**
 * @class LensModel
 * @brief Empirical image-field lens controls. Inputs are scene-linear AP0 RGBA;
 * spectral glass transmission is applied separately at negative exposure.
 */
class LensModel {
public:
    /**
     * @brief Empirical lens-field, distortion, colour-fringing and highlight-scatter controls.
     */
    struct Settings {
        bool enabled = false;
        float center_x = 0.5f;
        float center_y = 0.5f;
        float edge_softness = 0.0f;     // Maximum peripheral blur radius, pixels.
        float swirl = 0.0f;             // Tangential blur orientation, -1..1.
        float oval = 0.0f;              // Vertical highlight elongation, 0..1.
        float distortion = 0.0f;        // Signed radial distortion: +barrel, -pincushion.
        float chromatic_spread = 0.0f;  // Red/blue radial displacement, pixels.
        float vignette_stops = 0.0f;
        float glass_tone = 0.0f;  // Spectral blue/red transmission tilt.
        float bloom_strength = 0.0f;
        float bloom_radius = 24.0f;        // Pixels at the current render resolution.
        float highlight_threshold = 0.8f;  // Linear AP0 luminance.
        float flare_strength = 0.0f;
        float flare_length = 160.0f;  // Horizontal streak length in pixels.
        float ghost_strength = 0.0f;  // Mirrored, softened highlight ghosts.
    };

    /**
     * @brief Reusable image buffers and highlight sources shared by lens-effect passes.
     */
    struct Workspace {
        /**
         * @brief Position, RGB intensity and selection score for a compact highlight source.
         */
        struct FlareSource {
            float x = 0.0f;
            float y = 0.0f;
            float rgb[3] = {};

            float score = 0.0f;
        };
        std::vector<float> output;
        std::vector<float> highlights;
        std::vector<float> temporary;
        std::vector<float> bloom;
        std::vector<float> flare;
        std::vector<float> flare_horizontal;
        std::vector<float> flare_beam_width;
        std::vector<float> flare_beam_offset;
        std::vector<float> flare_halo_horizontal;
        std::vector<float> flare_wide_halo_horizontal;
        std::vector<float> ghost;
        std::vector<std::uint8_t> visited;
        std::vector<std::size_t> queue;
        std::vector<FlareSource> sources;
    };

    /**
     * @brief Checks that lens parameters are finite and within their supported ranges.
     */
    static bool valid(const Settings& settings)
    {
        return std::isfinite(settings.center_x) && settings.center_x >= 0.0f && settings.center_x <= 1.0f
               && std::isfinite(settings.center_y) && settings.center_y >= 0.0f && settings.center_y <= 1.0f
               && std::isfinite(settings.edge_softness) && settings.edge_softness >= 0.0f
               && settings.edge_softness <= 8.0f && std::isfinite(settings.swirl) && settings.swirl >= -1.0f
               && settings.swirl <= 1.0f && std::isfinite(settings.oval) && settings.oval >= 0.0f
               && settings.oval <= 1.0f && std::isfinite(settings.distortion) && settings.distortion >= -0.5f
               && settings.distortion <= 0.5f && std::isfinite(settings.chromatic_spread)
               && settings.chromatic_spread >= 0.0f && settings.chromatic_spread <= 4.0f
               && std::isfinite(settings.vignette_stops) && settings.vignette_stops >= 0.0f
               && settings.vignette_stops <= 10.0f && std::isfinite(settings.glass_tone) && settings.glass_tone >= -1.0f
               && settings.glass_tone <= 1.0f && std::isfinite(settings.bloom_strength)
               && settings.bloom_strength >= 0.0f && settings.bloom_strength <= 2.0f
               && std::isfinite(settings.bloom_radius) && settings.bloom_radius >= 1.0f
               && settings.bloom_radius <= 100.0f && std::isfinite(settings.highlight_threshold)
               && settings.highlight_threshold >= 0.0f && settings.highlight_threshold <= 4.0f
               && std::isfinite(settings.flare_strength) && settings.flare_strength >= 0.0f
               && settings.flare_strength <= 2.0f && std::isfinite(settings.flare_length)
               && settings.flare_length >= 1.0f && settings.flare_length <= 3000.0f
               && std::isfinite(settings.ghost_strength) && settings.ghost_strength >= 0.0f
               && settings.ghost_strength <= 2.0f;
    }

    /**
     * @brief Applies a separable box-blur pass to RGB data along the selected image axis.
     */
    static void box_blur(const std::vector<float>& input, std::vector<float>& output, int width, int height, int radius,
                         bool horizontal)
    {
        output.resize(input.size());

        if (radius <= 0) {
            std::copy(input.begin(), input.end(), output.begin());
            return;
        }

        const int count = horizontal ? width : height;
        const int lines = horizontal ? height : width;
        const auto index = [&](int position, int line, int channel) {
            const int x = horizontal ? position : line;
            const int y = horizontal ? line : position;

            return (static_cast<std::size_t>(y) * width + x) * 3u + channel;
        };

        for (int line = 0; line < lines; ++line) {
            for (int channel = 0; channel < 3; ++channel) {
                float sum = 0.0f;

                for (int tap = -radius; tap <= radius; ++tap)
                    sum += input[index(std::clamp(tap, 0, count - 1), line, channel)];

                const float scale = 1.0f / static_cast<float>(2 * radius + 1);

                for (int position = 0; position < count; ++position) {
                    output[index(position, line, channel)] = sum * scale;
                    sum -= input[index(std::clamp(position - radius, 0, count - 1), line, channel)];
                    sum += input[index(std::clamp(position + radius + 1, 0, count - 1), line, channel)];
                }
            }
        }
    }

    /**
     * @brief Returns the AP0-weighted luminance used to select highlight sources.
     */
    static float highlight_luminance(const float* rgb)
    {
        return std::max(0.0f, 0.34396645f * rgb[0] + 0.72816610f * rgb[1] - 0.07213255f * rgb[2]);
    }

    /**
     * @brief Groups and ranks highlight regions in the reduced-resolution workspace.
     */
    static void find_flare_sources(int width, int height, Workspace& workspace)
    {
        const std::size_t count = static_cast<std::size_t>(width) * height;

        workspace.visited.assign(count, 0);
        workspace.sources.clear();

        float maximum = 0.0f;

        for (std::size_t pixel = 0; pixel < count; ++pixel)
            maximum = std::max(maximum, highlight_luminance(workspace.highlights.data() + 3 * pixel));

        if (maximum <= 0.0f)
            return;

        const float cutoff = std::max(0.04f, 0.20f * maximum);
        const auto active = [&](std::size_t pixel) {
            return highlight_luminance(workspace.highlights.data() + 3 * pixel) >= cutoff;
        };

        for (std::size_t start = 0; start < count; ++start) {
            if (workspace.visited[start] || !active(start))
                continue;

            workspace.queue.clear();
            workspace.queue.push_back(start);
            workspace.visited[start] = 1;

            float weight = 0.0f, weighted_x = 0.0f, weighted_y = 0.0f, peak = 0.0f;
            std::size_t peak_pixel = start;

            for (std::size_t head = 0; head < workspace.queue.size(); ++head) {
                const std::size_t pixel = workspace.queue[head];
                const int x = static_cast<int>(pixel % width);
                const int y = static_cast<int>(pixel / width);
                const float luminance = highlight_luminance(workspace.highlights.data() + 3 * pixel);

                weight += luminance;
                weighted_x += x * luminance;
                weighted_y += y * luminance;

                if (luminance > peak) {
                    peak = luminance;
                    peak_pixel = pixel;
                }

                const auto visit = [&](std::size_t neighbor) {
                    if (!workspace.visited[neighbor] && active(neighbor)) {
                        workspace.visited[neighbor] = 1;
                        workspace.queue.push_back(neighbor);
                    }
                };

                if (x > 0)
                    visit(pixel - 1);
                if (x + 1 < width)
                    visit(pixel + 1);
                if (y > 0)
                    visit(pixel - width);
                if (y + 1 < height)
                    visit(pixel + width);
            }
            // A bright sky or wall is not a discrete flare source.
            if (weight <= 0.0f || workspace.queue.size() > std::max<std::size_t>(1u, count / 20u))
                continue;

            Workspace::FlareSource source;

            source.x = weighted_x / weight;
            source.y = weighted_y / weight;
            // Optical scatter grows with a hot source, but should not inherit
            // unbounded scene-linear exposure and wash out the frame.
            const float source_gain = 2.0f * (1.0f - std::exp(-0.5f * peak)) / peak;

            for (int channel = 0; channel < 3; ++channel)
                source.rgb[channel] = workspace.highlights[3 * peak_pixel + channel] * source_gain;

            source.score = peak * std::sqrt(static_cast<float>(std::min<std::size_t>(workspace.queue.size(), 16u)));

            if (workspace.sources.size() < 16u) {
                workspace.sources.push_back(source);
            }
            else {
                const auto weakest = std::min_element(workspace.sources.begin(), workspace.sources.end(),
                                                      [](const Workspace::FlareSource& a,
                                                         const Workspace::FlareSource& b) { return a.score < b.score; });

                if (source.score > weakest->score)
                    *weakest = source;
            }
        }

        std::sort(workspace.sources.begin(), workspace.sources.end(),
                  [](const Workspace::FlareSource& a, const Workspace::FlareSource& b) { return a.score > b.score; });

        std::size_t selected_count = 0;

        for (std::size_t candidate = 0; candidate < workspace.sources.size(); ++candidate) {
            const auto source = workspace.sources[candidate];

            if (selected_count > 0 && source.score < workspace.sources.front().score * 0.18f)
                break;

            bool nearby = false;

            for (std::size_t previous_index = 0; previous_index < selected_count; ++previous_index) {
                const auto& previous = workspace.sources[previous_index];
                const float dx = source.x - previous.x, dy = source.y - previous.y;

                if (dx * dx + dy * dy < 64.0f) {
                    nearby = true;
                    break;
                }
            }

            if (!nearby)
                workspace.sources[selected_count++] = source;
            if (selected_count == 4u)
                break;
        }

        workspace.sources.resize(selected_count);
    }

    /**
     * @brief Accumulates anamorphic-style flare from the selected highlight sources.
     */
    static void draw_flare(int width, int height, const Settings& settings, Workspace& workspace)
    {
        workspace.flare.assign(static_cast<std::size_t>(width) * height * 3u, 0.0f);
        workspace.flare_horizontal.resize(width);
        workspace.flare_beam_width.resize(width);
        workspace.flare_beam_offset.resize(width);
        workspace.flare_halo_horizontal.resize(width);
        workspace.flare_wide_halo_horizontal.resize(width);

        const float half_length = std::max(1.0f, settings.flare_length / 8.0f);
        const float halo_radius = std::min(std::max(2.0f, settings.flare_length / 64.0f),
                                           static_cast<float>(std::max(width, height)) * 0.15f);

        const float wide_radius = halo_radius * 2.0f;
        const float beam_width = std::clamp(halo_radius * 0.40f, 1.0f, 5.0f);
        const float center_x = settings.center_x * (width - 1);
        const float center_y = settings.center_y * (height - 1);
        const auto soft_support = [](float radius) {
            // The drawing window ends at three radii. Ease its last quarter
            // to zero so a bright source cannot reveal a rectangular edge.
            const float t = std::clamp((3.0f - std::abs(radius)) / 0.75f, 0.0f, 1.0f);

            return t * t * (3.0f - 2.0f * t);
        };

        for (const auto& source : workspace.sources) {
            // A dim, slightly displaced veil gives the glow a less mechanical
            // shape while staying fixed for a given highlight and optical center.
            const float veil_x = source.x + 0.08f * (center_x - source.x);
            const float veil_y = source.y + 0.08f * (center_y - source.y);
            // Broad, overlapping lobes mimic uneven internal reflections.
            // Their positions vary continuously with the source so motion does
            // not introduce frame-to-frame noise or hard changes.
            const float phase = 0.6f * std::sin(source.x * 0.017f + source.y * 0.031f);
            const float inward_sign = center_x >= source.x ? 1.0f : -1.0f;
            const int y0 = std::max(0, static_cast<int>(std::floor(
                                           std::min(source.y - 3.0f * halo_radius, veil_y - 3.0f * wide_radius))));

            const int y1 = std::min(height - 1, static_cast<int>(std::ceil(std::max(source.y + 3.0f * halo_radius,
                                                                                    veil_y + 3.0f * wide_radius))));

            const float horizontal_radius = std::max(half_length, halo_radius);
            const int x0 = std::max(0, static_cast<int>(std::floor(std::min(source.x - 3.0f * horizontal_radius,
                                                                            veil_x - 3.0f * wide_radius))));

            const int x1 = std::min(width - 1, static_cast<int>(std::ceil(std::max(source.x + 3.0f * horizontal_radius,
                                                                                   veil_x + 3.0f * wide_radius))));

            for (int x = x0; x <= x1; ++x) {
                const float dx = x - source.x;
                const bool inward = dx * (center_x - source.x) > 0.0f;
                const float distance = dx / half_length;
                const float lobe_a = (distance - inward_sign * (0.70f + phase * 0.18f)) / 0.44f;
                const float lobe_b = (distance + inward_sign * (0.92f - phase * 0.14f)) / 0.62f;
                const float shape = 0.78f + 0.30f * std::exp(-0.5f * lobe_a * lobe_a)
                                    + 0.16f * std::exp(-0.5f * lobe_b * lobe_b);

                workspace.flare_horizontal[x] = shape * std::exp(-(inward ? 1.25f : 1.75f) * std::abs(dx) / half_length)
                                                * soft_support(dx / horizontal_radius);
                workspace.flare_beam_width[x] = beam_width
                                                * (0.90f + 0.22f * std::exp(-0.5f * lobe_a * lobe_a)
                                                   + 0.12f * std::exp(-0.5f * lobe_b * lobe_b));
                workspace.flare_beam_offset[x] = 0.18f * beam_width * std::sin(1.3f * distance + phase);

                const float halo_x = dx / halo_radius;

                workspace.flare_halo_horizontal[x] = std::exp(-0.5f * halo_x * halo_x) * soft_support(halo_x);

                const float veil_dx = (x - veil_x) / wide_radius;

                workspace.flare_wide_halo_horizontal[x] = std::exp(-0.5f * veil_dx * veil_dx) * soft_support(veil_dx);
            }

            for (int y = y0; y <= y1; ++y) {
                const float dy = y - source.y;
                const float core_y = dy / 1.1f;
                const float halo_y = dy / halo_radius;
                const float veil_y_distance = (y - veil_y) / wide_radius;
                const float halo_vertical = std::exp(-0.5f * halo_y * halo_y) * soft_support(halo_y);
                const float veil_vertical = std::exp(-0.5f * veil_y_distance * veil_y_distance)
                                            * soft_support(veil_y_distance);

                const float core_vertical = std::exp(-0.5f * core_y * core_y);

                for (int x = x0; x <= x1; ++x) {
                    const float beam_y = (dy - workspace.flare_beam_offset[x]) / workspace.flare_beam_width[x];

                    const float beam_vertical = std::exp(-0.5f * beam_y * beam_y);
                    const float halo = 0.11f * workspace.flare_halo_horizontal[x] * halo_vertical
                                       + 0.025f * workspace.flare_wide_halo_horizontal[x] * veil_vertical;

                    const float beam = workspace.flare_horizontal[x] * (0.09f * beam_vertical + 0.015f * core_vertical);

                    const std::size_t index = (static_cast<std::size_t>(y) * width + x) * 3u;

                    for (int channel = 0; channel < 3; ++channel)
                        workspace.flare[index + channel] += source.rgb[channel] * (halo + beam);
                }
            }
        }
    }

    /**
     * @brief Accumulates reflected highlight ghosts around the configured optical centre.
     */
    static void draw_ghosts(int width, int height, const Settings& settings, Workspace& workspace)
    {
        workspace.ghost.assign(static_cast<std::size_t>(width) * height * 3u, 0.0f);

        const float radius = std::max(0.75f, settings.bloom_radius / 24.0f);

        for (const auto& source : workspace.sources) {
            const float cx = 2.0f * settings.center_x * (width - 1) - source.x;
            const float cy = 2.0f * settings.center_y * (height - 1) - source.y;
            const int x0 = std::max(0, static_cast<int>(std::floor(cx - 3.0f * radius)));
            const int x1 = std::min(width - 1, static_cast<int>(std::ceil(cx + 3.0f * radius)));
            const int y0 = std::max(0, static_cast<int>(std::floor(cy - 3.0f * radius)));
            const int y1 = std::min(height - 1, static_cast<int>(std::ceil(cy + 3.0f * radius)));

            for (int y = y0; y <= y1; ++y) {
                for (int x = x0; x <= x1; ++x) {
                    const float dx = (x - cx) / radius, dy = (y - cy) / radius;
                    const float falloff = std::exp(-0.5f * (dx * dx + dy * dy));
                    const std::size_t index = (static_cast<std::size_t>(y) * width + x) * 3u;

                    for (int channel = 0; channel < 3; ++channel)
                        workspace.ghost[index + channel] += 0.05f * source.rgb[channel] * falloff;
                }
            }
        }
    }

    /**
     * @brief Returns the normalized radial lens-field falloff at the pixel position.
     */
    static float field(float x, float y, int width, int height, const Settings& settings)
    {
        const float dx = (x / std::max(width - 1, 1) - settings.center_x);
        const float dy = (y / std::max(height - 1, 1) - settings.center_y);
        const float radius = std::sqrt(dx * dx + dy * dy);
        const float corners[4] = { std::hypot(settings.center_x, settings.center_y),
                                   std::hypot(1.0f - settings.center_x, settings.center_y),
                                   std::hypot(settings.center_x, 1.0f - settings.center_y),
                                   std::hypot(1.0f - settings.center_x, 1.0f - settings.center_y) };

        const float maximum = *std::max_element(corners, corners + 4);
        const float t = std::clamp(radius / std::max(maximum, 1e-6f), 0.0f, 1.0f);

        return t * t * (3.0f - 2.0f * t);
    }

    /**
     * @brief Applies enabled lens effects in place to strided scene-linear AP0 RGBA pixels.
     */
    static void apply_rgba(float* pixels, int width, int height, std::ptrdiff_t row_bytes, const Settings& settings,
                           Workspace& workspace)
    {
        if (!settings.enabled || !pixels || width <= 0 || height <= 0
            || row_bytes < static_cast<std::ptrdiff_t>(width) * 4 * static_cast<std::ptrdiff_t>(sizeof(float))
            || (settings.edge_softness == 0.0f && settings.distortion == 0.0f && settings.chromatic_spread == 0.0f
                && settings.vignette_stops == 0.0f && settings.bloom_strength == 0.0f && settings.flare_strength == 0.0f
                && settings.ghost_strength == 0.0f))
            return;

        const std::size_t stride = static_cast<std::size_t>(row_bytes) / sizeof(float);

        workspace.output.resize(stride * static_cast<std::size_t>(height));

        const int low_width = (width + 3) / 4, low_height = (height + 3) / 4;

        if (settings.bloom_strength > 0.0f || settings.flare_strength > 0.0f || settings.ghost_strength > 0.0f) {
            workspace.highlights.resize(static_cast<std::size_t>(low_width) * low_height * 3u);

            for (int ly = 0; ly < low_height; ++ly) {
                for (int lx = 0; lx < low_width; ++lx) {
                    float sum[3] = {};

                    int count = 0;

                    for (int oy = 0; oy < 4 && ly * 4 + oy < height; ++oy) {
                        for (int ox = 0; ox < 4 && lx * 4 + ox < width; ++ox) {
                            const float* rgb = pixels + static_cast<std::size_t>(ly * 4 + oy) * stride
                                               + 4 * (lx * 4 + ox);

                            const float luminance = highlight_luminance(rgb);
                            const float weight = luminance > 0.0f
                                                     ? std::max(0.0f, luminance - settings.highlight_threshold)
                                                           / luminance
                                                     : 0.0f;

                            for (int channel = 0; channel < 3; ++channel)
                                sum[channel] += std::max(0.0f, rgb[channel]) * weight;

                            ++count;
                        }
                    }

                    for (int channel = 0; channel < 3; ++channel)
                        workspace.highlights[(static_cast<std::size_t>(ly) * low_width + lx) * 3u + channel]
                            = sum[channel] / static_cast<float>(count);
                }
            }

            if (settings.bloom_strength > 0.0f) {
                // Repeated boxes approximate a smooth, round point-spread
                // function without a full-resolution convolution buffer.
                const int radius = std::max(1, static_cast<int>(std::lround(settings.bloom_radius / 8.0f)));
                const std::vector<float>* input = &workspace.highlights;

                for (int pass = 0; pass < 3; ++pass) {
                    box_blur(*input, workspace.temporary, low_width, low_height, radius, true);
                    box_blur(workspace.temporary, workspace.bloom, low_width, low_height, radius, false);
                    input = &workspace.bloom;
                }
            }

            if (settings.flare_strength > 0.0f || settings.ghost_strength > 0.0f) {
                find_flare_sources(low_width, low_height, workspace);

                if (settings.flare_strength > 0.0f)
                    draw_flare(low_width, low_height, settings, workspace);

                if (settings.ghost_strength > 0.0f)
                    draw_ghosts(low_width, low_height, settings, workspace);
            }
        }

        const auto sample_low = [&](const std::vector<float>& image, float x, float y, int channel) {
            const float lx = std::clamp((x + 0.5f) * 0.25f - 0.5f, 0.0f, static_cast<float>(low_width - 1));

            const float ly = std::clamp((y + 0.5f) * 0.25f - 0.5f, 0.0f, static_cast<float>(low_height - 1));

            const int x0 = static_cast<int>(lx), y0 = static_cast<int>(ly);
            const int x1 = std::min(x0 + 1, low_width - 1), y1 = std::min(y0 + 1, low_height - 1);
            const float fx = lx - x0, fy = ly - y0;
            const auto at = [&](int xx, int yy) {
                return image[(static_cast<std::size_t>(yy) * low_width + xx) * 3u + channel];
            };

            return (at(x0, y0) * (1.0f - fx) + at(x1, y0) * fx) * (1.0f - fy)
                   + (at(x0, y1) * (1.0f - fx) + at(x1, y1) * fx) * fy;
        };

        const float corner_radius = std::max({ std::hypot(settings.center_x, settings.center_y),
                                               std::hypot(1.0f - settings.center_x, settings.center_y),
                                               std::hypot(settings.center_x, 1.0f - settings.center_y),
                                               std::hypot(1.0f - settings.center_x, 1.0f - settings.center_y) });

        const float center_px = settings.center_x * (width - 1);
        const float center_py = settings.center_y * (height - 1);
        const float farthest_x = std::max(center_px, static_cast<float>(width - 1) - center_px);
        const float farthest_y = std::max(center_py, static_cast<float>(height - 1) - center_py);
        const float inverse_corner_pixels = 1.0f / std::max(std::hypot(farthest_x, farthest_y), 1e-6f);
        const float distortion_fit = settings.distortion > 0.0f ? 1.0f / (1.0f + settings.distortion) : 1.0f;

        const auto sample = [&](float x, float y, int channel) {
            x = std::clamp(x, 0.0f, static_cast<float>(width - 1));
            y = std::clamp(y, 0.0f, static_cast<float>(height - 1));

            const int x0 = static_cast<int>(x), y0 = static_cast<int>(y);
            const int x1 = std::min(x0 + 1, width - 1), y1 = std::min(y0 + 1, height - 1);
            const float fx = x - x0, fy = y - y0;
            const float a = pixels[static_cast<std::size_t>(y0) * stride + 4 * x0 + channel];
            const float b = pixels[static_cast<std::size_t>(y0) * stride + 4 * x1 + channel];
            const float c = pixels[static_cast<std::size_t>(y1) * stride + 4 * x0 + channel];
            const float d = pixels[static_cast<std::size_t>(y1) * stride + 4 * x1 + channel];

            return (a + (b - a) * fx) * (1.0f - fy) + (c + (d - c) * fx) * fy;
        };

        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                const float nx = static_cast<float>(x) / std::max(width - 1, 1) - settings.center_x;
                const float ny = static_cast<float>(y) / std::max(height - 1, 1) - settings.center_y;
                const float t = std::clamp(std::hypot(nx, ny) / std::max(corner_radius, 1e-6f), 0.0f, 1.0f);
                const float f = t * t * (3.0f - 2.0f * t);
                const float vx = x - center_px;
                const float vy = y - center_py;
                const float distorted_radius = std::hypot(vx, vy) * inverse_corner_pixels;
                const float radius_squared = distorted_radius * distorted_radius;
                const float distortion_scale = settings.distortion < 0.0f
                                                   ? 1.0f / (1.0f - settings.distortion * radius_squared)
                                                   : (1.0f + settings.distortion * radius_squared) * distortion_fit;

                const float source_x = center_px + vx * distortion_scale;
                const float source_y = center_py + vy * distortion_scale;
                const float inv_radius = 1.0f / std::max(std::hypot(vx, vy), 1e-6f);
                const float radial_x = vx * inv_radius, radial_y = vy * inv_radius;
                // The nominal focus plane stays nearly sharp through the
                // middle of the field, then rolls off toward the corners.
                const float blur = std::max(0.0f, settings.edge_softness) * f * f;
                const float angle = blur > 0.0f ? settings.swirl * std::sqrt(f) * 1.57079632679f : 0.0f;

                const float axis_x = std::cos(angle) * radial_x - std::sin(angle) * radial_y;
                const float axis_y = std::sin(angle) * radial_x + std::cos(angle) * radial_y;
                const float oval_x = axis_x * (1.0f - settings.oval);
                const float oval_y = axis_y * (1.0f - settings.oval) + settings.oval;
                const float oval_norm = 1.0f / std::max(std::hypot(oval_x, oval_y), 1e-6f);
                const float major_x = oval_x * oval_norm, major_y = oval_y * oval_norm;
                const float minor_x = -major_y, minor_y = major_x;
                // Mild field astigmatism exists without swirl. Strong swirl
                // narrows the cross-axis PSF so its tangential orientation
                // remains visible instead of rotating a near-round blur.
                // Oval independently narrows that cross-axis further.
                const float minor_blur = blur * (1.0f - 0.25f * f) * (1.0f - 0.8f * settings.oval)
                                         * (1.0f - 0.75f * std::abs(settings.swirl) * f);
                // The base falloff is deliberately gentle through the
                // mid-field. Extend only the swirled major axis there so its
                // tangential shape reads before the extreme corners; the
                // center and the configured corner radius stay unchanged.
                const float major_blur = blur * (1.0f + 2.0f * std::abs(settings.swirl) * (1.0f - f));
                // Reach deeper into the image while retaining the requested
                // stop value at the corners and a smooth neutral center.
                const float vignette_field = f * (1.5f - 0.5f * f);
                const float gain = std::exp2(-settings.vignette_stops * vignette_field);
                const std::size_t index = static_cast<std::size_t>(y) * stride + 4 * x;

                for (int channel = 0; channel < 3; ++channel) {
                    const float displacement = (channel == 0   ? 1.0f
                                                : channel == 2 ? -1.0f
                                                               : 0.0f)
                                               * settings.chromatic_spread * f;

                    const float sx = source_x + radial_x * displacement;
                    const float sy = source_y + radial_y * displacement;
                    float value = displacement == 0.0f && settings.distortion == 0.0f ? pixels[index + channel]
                                                                                      : sample(sx, sy, channel);

                    if (blur > 0.0f) {
                        const float mx = major_x * major_blur, my = major_y * major_blur;
                        const float nx = minor_x * minor_blur, ny = minor_y * minor_blur;
                        // A rotated 3x3 binomial PSF has a continuous core
                        // and directional loss of fine detail. Positive taps
                        // preserve low frequencies and avoid ringing.
                        value = 0.25f * value
                                + 0.125f
                                      * (sample(sx + mx, sy + my, channel) + sample(sx - mx, sy - my, channel)
                                         + sample(sx + nx, sy + ny, channel) + sample(sx - nx, sy - ny, channel))
                                + 0.0625f
                                      * (sample(sx + mx + nx, sy + my + ny, channel)
                                         + sample(sx + mx - nx, sy + my - ny, channel)
                                         + sample(sx - mx + nx, sy - my + ny, channel)
                                         + sample(sx - mx - nx, sy - my - ny, channel));
                    }

                    if (settings.bloom_strength > 0.0f)
                        value += settings.bloom_strength * sample_low(workspace.bloom, source_x, source_y, channel);

                    if (settings.flare_strength > 0.0f)
                        value += settings.flare_strength * sample_low(workspace.flare, source_x, source_y, channel);

                    if (settings.ghost_strength > 0.0f) {
                        value += settings.ghost_strength * sample_low(workspace.ghost, source_x, source_y, channel);
                    }

                    workspace.output[index + channel] = value * gain;
                }

                workspace.output[index + 3] = pixels[index + 3];
            }
        }

        for (int y = 0; y < height; ++y) {
            std::copy_n(workspace.output.data() + static_cast<std::size_t>(y) * stride,
                        static_cast<std::size_t>(width) * 4u, pixels + static_cast<std::size_t>(y) * stride);
        }
    }
};
