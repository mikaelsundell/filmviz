// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "diagramwriter.h"

#include <OpenImageIO/imagebuf.h>
#include <OpenImageIO/imagebufalgo.h>
#include <OpenImageIO/imageio.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <limits>
#include <utility>
#include <vector>

using namespace OIIO;

namespace {

struct PlotMapper {
    float xmin = 0.0f;
    float xmax = 1.0f;
    float ymin = 0.0f;
    float ymax = 1.0f;

    int width = 1200;
    int height = 800;

    int margin_left = 100;
    int margin_right = 40;
    // Extra room at the top for:
    //   title
    //   optional secondary x-axis title
    //   optional secondary x-axis values
    int margin_top = 120;
    int margin_bottom = 90;

    bool log_x = false;
    bool log_y = false;

    static float axis_coordinate(float value, bool logarithmic)
    {
        if (!logarithmic) {
            return value;
        }

        return std::log10(std::max(value, 1e-20f));
    }

    void to_pixel(float x, float y, int& px, int& py) const
    {
        const float mapped_x = axis_coordinate(x, log_x);

        const float mapped_xmin = axis_coordinate(xmin, log_x);

        const float mapped_xmax = axis_coordinate(xmax, log_x);

        const float mapped_y = axis_coordinate(y, log_y);

        const float mapped_ymin = axis_coordinate(ymin, log_y);

        const float mapped_ymax = axis_coordinate(ymax, log_y);

        const float nx = (mapped_x - mapped_xmin) / std::max(1e-12f, mapped_xmax - mapped_xmin);

        const float ny = (mapped_y - mapped_ymin) / std::max(1e-12f, mapped_ymax - mapped_ymin);

        const int plot_width = width - margin_left - margin_right;

        const int plot_height = height - margin_top - margin_bottom;

        px = margin_left + static_cast<int>(std::lround(nx * plot_width));

        py = margin_top + plot_height - static_cast<int>(std::lround(ny * plot_height));
    }
};

void
draw_line(ImageBuf& image, int x0, int y0, int x1, int y1, const float* rgb)
{
    const int dx = std::abs(x1 - x0);

    const int dy = std::abs(y1 - y0);

    const int steps = std::max(dx, dy);

    if (steps <= 0) {
        image.setpixel(x0, y0, rgb);

        return;
    }

    for (int i = 0; i <= steps; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(steps);

        const int x = static_cast<int>(std::lround(x0 + t * (x1 - x0)));

        const int y = static_cast<int>(std::lround(y0 + t * (y1 - y0)));

        image.setpixel(x, y, rgb);
    }
}

void
draw_line_thick(ImageBuf& image, int x0, int y0, int x1, int y1, const float* rgb, int radius = 1)
{
    for (int oy = -radius; oy <= radius; ++oy) {
        for (int ox = -radius; ox <= radius; ++ox) {
            if (ox * ox + oy * oy > radius * radius) {
                continue;
            }

            draw_line(image, x0 + ox, y0 + oy, x1 + ox, y1 + oy, rgb);
        }
    }
}


void
draw_marker(ImageBuf& image, int cx, int cy, const float* rgb, int radius)
{
    radius = std::max(1, radius);

    for (int oy = -radius; oy <= radius; ++oy) {
        for (int ox = -radius; ox <= radius; ++ox) {
            if (ox * ox + oy * oy > radius * radius) {
                continue;
            }

            const int px = cx + ox;
            const int py = cy + oy;

            if (px >= 0 && px < image.spec().width && py >= 0 && py < image.spec().height) {
                image.setpixel(px, py, rgb);
            }
        }
    }
}

const unsigned char*
glyph5x7(char c)
{
    static const unsigned char blank[7] = { 0, 0, 0, 0, 0, 0, 0 };

    static const unsigned char digits[10][7] = { { 14, 17, 19, 21, 25, 17, 14 }, { 4, 12, 4, 4, 4, 4, 14 },
                                                 { 14, 17, 1, 2, 4, 8, 31 },     { 30, 1, 1, 14, 1, 1, 30 },
                                                 { 2, 6, 10, 18, 31, 2, 2 },     { 31, 16, 16, 30, 1, 1, 30 },
                                                 { 14, 16, 16, 30, 17, 17, 14 }, { 31, 1, 2, 4, 8, 8, 8 },
                                                 { 14, 17, 17, 14, 17, 17, 14 }, { 14, 17, 17, 15, 1, 1, 14 } };

    static const unsigned char letters[26][7]
        = { { 14, 17, 17, 31, 17, 17, 17 }, { 30, 17, 17, 30, 17, 17, 30 }, { 14, 17, 16, 16, 16, 17, 14 },
            { 30, 17, 17, 17, 17, 17, 30 }, { 31, 16, 16, 30, 16, 16, 31 }, { 31, 16, 16, 30, 16, 16, 16 },
            { 14, 17, 16, 23, 17, 17, 15 }, { 17, 17, 17, 31, 17, 17, 17 }, { 14, 4, 4, 4, 4, 4, 14 },
            { 7, 2, 2, 2, 18, 18, 12 },     { 17, 18, 20, 24, 20, 18, 17 }, { 16, 16, 16, 16, 16, 16, 31 },
            { 17, 27, 21, 21, 17, 17, 17 }, { 17, 25, 25, 21, 19, 19, 17 }, { 14, 17, 17, 17, 17, 17, 14 },
            { 30, 17, 17, 30, 16, 16, 16 }, { 14, 17, 17, 17, 21, 18, 13 }, { 30, 17, 17, 30, 20, 18, 17 },
            { 15, 16, 16, 14, 1, 1, 30 },   { 31, 4, 4, 4, 4, 4, 4 },       { 17, 17, 17, 17, 17, 17, 14 },
            { 17, 17, 17, 17, 17, 10, 4 },  { 17, 17, 17, 21, 21, 21, 10 }, { 17, 17, 10, 4, 10, 17, 17 },
            { 17, 17, 10, 4, 4, 4, 4 },     { 31, 1, 2, 4, 8, 16, 31 } };

    static const unsigned char dot[7] = { 0, 0, 0, 0, 0, 4, 4 };

    static const unsigned char dash[7] = { 0, 0, 0, 31, 0, 0, 0 };

    static const unsigned char slash[7] = { 1, 2, 2, 4, 8, 8, 16 };

    static const unsigned char colon[7] = { 0, 4, 4, 0, 4, 4, 0 };

    static const unsigned char plus[7] = { 0, 4, 4, 31, 4, 4, 0 };

    if (c >= 'a' && c <= 'z') {
        c = static_cast<char>(c - 'a' + 'A');
    }

    if (c >= '0' && c <= '9') {
        return digits[c - '0'];
    }

    if (c >= 'A' && c <= 'Z') {
        return letters[c - 'A'];
    }

    switch (c) {
    case '.': return dot;
    case '-': return dash;
    case '/': return slash;
    case ':': return colon;
    case '+': return plus;
    default: return blank;
    }
}

void
draw_char(ImageBuf& image, int x, int y, char c, const float* rgb, int scale)
{
    const unsigned char* glyph = glyph5x7(c);

    for (int row = 0; row < 7; ++row) {
        for (int col = 0; col < 5; ++col) {
            if ((glyph[row] & (1u << (4 - col))) == 0) {
                continue;
            }

            for (int sy = 0; sy < scale; ++sy) {
                for (int sx = 0; sx < scale; ++sx) {
                    const int px = x + col * scale + sx;

                    const int py = y + row * scale + sy;

                    if (px >= 0 && px < image.spec().width && py >= 0 && py < image.spec().height) {
                        image.setpixel(px, py, rgb);
                    }
                }
            }
        }
    }
}

int
text_width(const std::string& text, int scale)
{
    if (text.empty()) {
        return 0;
    }

    return static_cast<int>(text.size()) * 6 * scale - scale;
}

void
draw_text(ImageBuf& image, int x, int y, const std::string& text, const float* rgb, int scale = 1)
{
    int cursor = x;

    for (char c : text) {
        draw_char(image, cursor, y, c, rgb, scale);

        cursor += 6 * scale;
    }
}

std::string
format_value(float value)
{
    char buffer[64];

    const float abs_value = std::abs(value);

    if (abs_value >= 1000.0f) {
        std::snprintf(buffer, sizeof(buffer), "%.0f", value);
    }
    else if (abs_value >= 10.0f) {
        std::snprintf(buffer, sizeof(buffer), "%.1f", value);
    }
    else {
        std::snprintf(buffer, sizeof(buffer), "%.2f", value);
    }

    return std::string(buffer);
}

std::string
output_stem(const std::string& filename)
{
    const std::size_t slash = filename.find_last_of("/\\");

    const std::size_t dot = filename.find_last_of('.');

    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) {
        return filename;
    }

    return filename.substr(0, dot);
}

void
expand_range(float& minimum, float& maximum, float padding_fraction)
{
    if (!std::isfinite(minimum) || !std::isfinite(maximum)) {
        minimum = 0.0f;
        maximum = 1.0f;

        return;
    }

    if (std::abs(maximum - minimum) < 1e-8f) {
        const float center = 0.5f * (minimum + maximum);

        minimum = center - 0.5f;
        maximum = center + 0.5f;

        return;
    }

    const float margin = std::max(0.0f, padding_fraction) * (maximum - minimum);

    minimum -= margin;
    maximum += margin;
}

float
axis_display_value(float native_value, float scale, float offset)
{
    return native_value * scale + offset;
}

SampledCurve
sample_curve_for_simulation(const SampledCurve& source, float wavelength_min_nm, float wavelength_max_nm,
                            float wavelength_step_nm)
{
    SampledCurve result;

    if (!source.valid() || wavelength_step_nm <= 0.0f || wavelength_max_nm < wavelength_min_nm) {
        return result;
    }

    for (float wavelength = wavelength_min_nm; wavelength <= wavelength_max_nm + 0.001f;
         wavelength += wavelength_step_nm) {
        result.x.push_back(wavelength);

        result.y.push_back(source.sample(wavelength, 0.0f));
    }

    return result;
}

SampledCurve
crop_curve_to_range(const SampledCurve& source, float wavelength_min_nm, float wavelength_max_nm)
{
    SampledCurve result;

    if (!source.valid()) {
        return result;
    }

    for (std::size_t i = 0; i < source.x.size(); ++i) {
        const float wavelength = source.x[i];

        if (wavelength < wavelength_min_nm || wavelength > wavelength_max_nm) {
            continue;
        }

        result.x.push_back(wavelength);

        result.y.push_back(source.y[i]);
    }

    return result;
}

std::string
format_wavelength_metadata(float wavelength_min_nm, float wavelength_max_nm, float wavelength_step_nm,
                           std::size_t sample_count)
{
    char buffer[256];

    std::snprintf(buffer, sizeof(buffer), "RANGE %.0F-%.0F NM  STEP %.0F NM  SAMPLES %zu  NORMALIZED PEAK 1.0",
                  wavelength_min_nm, wavelength_max_nm, wavelength_step_nm, sample_count);

    return std::string(buffer);
}

}  // namespace

bool
DiagramWriter::write_plot(const std::string& filename, const std::vector<Series>& series, const PlotOptions& options)
{
    float xmin = std::numeric_limits<float>::max();

    float xmax = -std::numeric_limits<float>::max();

    float ymin = std::numeric_limits<float>::max();

    float ymax = -std::numeric_limits<float>::max();

    bool have_data = false;

    for (const auto& s : series) {
        if (s.curve == nullptr || !s.curve->valid()) {
            continue;
        }

        for (float x : s.curve->x) {
            xmin = std::min(xmin, x);
            xmax = std::max(xmax, x);
        }

        for (float y : s.curve->y) {
            ymin = std::min(ymin, y);
            ymax = std::max(ymax, y);
        }

        have_data = true;
    }

    if (!have_data) {
        std::cerr << "warning: diagram has no data: " << filename << std::endl;

        return false;
    }

    if (options.has_x_range) {
        xmin = options.x_min;
        xmax = options.x_max;
    }

    if (options.has_y_range) {
        ymin = options.y_min;
        ymax = options.y_max;
    }

    if (options.log_x && (xmin <= 0.0f || xmax <= 0.0f)) {
        std::cerr << "warning: logarithmic x-axis requires positive range: " << filename << std::endl;

        return false;
    }

    if (options.log_y && (ymin <= 0.0f || ymax <= 0.0f)) {
        std::cerr << "warning: logarithmic y-axis requires positive range: " << filename << std::endl;

        return false;
    }

    if (options.include_zero_x && !options.log_x) {
        xmin = std::min(xmin, 0.0f);
        xmax = std::max(xmax, 0.0f);
    }

    if (options.include_zero_y && !options.log_y) {
        ymin = std::min(ymin, 0.0f);
        ymax = std::max(ymax, 0.0f);
    }

    if (!options.has_x_range) {
        expand_range(xmin, xmax, options.x_padding_fraction);
    }

    if (!options.has_y_range) {
        expand_range(ymin, ymax, options.y_padding_fraction);
    }

    ImageSpec spec(options.width, options.height, 3, TypeDesc::FLOAT);

    ImageBuf image(spec);

    const float background[3] = { 0.02f, 0.02f, 0.02f };

    ImageBufAlgo::fill(image, background);

    PlotMapper map;

    map.xmin = xmin;
    map.xmax = xmax;
    map.ymin = ymin;
    map.ymax = ymax;
    map.width = options.width;
    map.height = options.height;
    map.log_x = options.log_x;
    map.log_y = options.log_y;

    const float grid_color[3] = { 0.12f, 0.12f, 0.12f };

    const float axis_color[3] = { 0.65f, 0.65f, 0.65f };

    const float text_color[3] = { 0.85f, 0.85f, 0.85f };

    const int plot_left = map.margin_left;

    const int plot_right = map.width - map.margin_right;

    const int plot_top = map.margin_top;

    const int plot_bottom = map.height - map.margin_bottom;

    // Bottom x-axis / vertical grid.
    const int x_divisions = std::max(1, options.x_divisions);

    for (int i = 0; i <= x_divisions; ++i) {
        const float tx = static_cast<float>(i) / static_cast<float>(x_divisions);

        const float x = options.log_x ? std::pow(10.0f, std::log10(xmin) + tx * (std::log10(xmax) - std::log10(xmin)))
                                      : xmin + tx * (xmax - xmin);

        int px0, py0;
        int px1, py1;

        map.to_pixel(x, ymin, px0, py0);

        map.to_pixel(x, ymax, px1, py1);

        draw_line(image, px0, py0, px1, py1, grid_color);

        const float bottom_value = axis_display_value(x, options.bottom_x_scale, options.bottom_x_offset);

        const std::string label = format_value(bottom_value);

        draw_text(image, px0 - text_width(label, 1) / 2, plot_bottom + 14, label, text_color, 1);
    }

    // Left y-axis / horizontal grid.
    const int y_divisions = std::max(1, options.y_divisions);

    for (int i = 0; i <= y_divisions; ++i) {
        const float ty = static_cast<float>(i) / static_cast<float>(y_divisions);

        const float y = options.log_y ? std::pow(10.0f, std::log10(ymin) + ty * (std::log10(ymax) - std::log10(ymin)))
                                      : ymin + ty * (ymax - ymin);

        int px0, py0;
        int px1, py1;

        map.to_pixel(xmin, y, px0, py0);

        map.to_pixel(xmax, y, px1, py1);

        draw_line(image, px0, py0, px1, py1, grid_color);

        const std::string label = format_value(y);

        draw_text(image, 8, py0 - 3, label, text_color, 1);
    }

    // Plot border.
    draw_line_thick(image, plot_left, plot_top, plot_right, plot_top, axis_color);

    draw_line_thick(image, plot_right, plot_top, plot_right, plot_bottom, axis_color);

    draw_line_thick(image, plot_right, plot_bottom, plot_left, plot_bottom, axis_color);

    draw_line_thick(image, plot_left, plot_bottom, plot_left, plot_top, axis_color);

    // Optional secondary top x-axis.
    //
    // Its tick positions are mapped from the same native x coordinate as the
    // curves, but the displayed values may use a different scale/offset.
    if (options.show_top_x_axis) {
        const int top_divisions = std::max(1, options.top_x_divisions);

        for (int i = 0; i <= top_divisions; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(top_divisions);

            const float native_x = xmin + t * (xmax - xmin);

            int px, py;

            map.to_pixel(native_x, ymax, px, py);

            // Small tick extending upward from the top border.
            draw_line(image, px, plot_top, px, plot_top - 7, axis_color);

            const float top_value = axis_display_value(native_x, options.top_x_scale, options.top_x_offset);

            const std::string label = format_value(top_value);

            draw_text(image, px - text_width(label, 1) / 2, plot_top - 22, label, text_color, 1);
        }
    }

    // Curves.
    for (const auto& s : series) {
        if (s.curve == nullptr || !s.curve->valid()) {
            continue;
        }

        const float color[3] = { s.color[0], s.color[1], s.color[2] };

        if (s.show_line) {
            for (std::size_t i = 1; i < s.curve->x.size(); ++i) {
                int x0, y0;
                int x1, y1;

                map.to_pixel(s.curve->x[i - 1], s.curve->y[i - 1], x0, y0);

                map.to_pixel(s.curve->x[i], s.curve->y[i], x1, y1);

                draw_line_thick(image, x0, y0, x1, y1, color, 1);
            }
        }

        // Overlay the original loaded CSV samples.
        if (s.show_markers) {
            for (std::size_t i = 0; i < s.curve->x.size(); ++i) {
                int px, py;

                map.to_pixel(s.curve->x[i], s.curve->y[i], px, py);

                draw_marker(image, px, py, color, s.marker_radius);
            }
        }
    }

    // Main title.
    const int title_scale = 2;

    draw_text(image, std::max(8, (options.width - text_width(options.title, title_scale)) / 2), 14, options.title,
              text_color, title_scale);

    if (!options.subtitle.empty()) {
        draw_text(image, std::max(8, (options.width - text_width(options.subtitle, 1)) / 2), 42, options.subtitle,
                  text_color, 1);
    }

    // Optional title for the top x-axis.
    if (options.show_top_x_axis && !options.top_x_label.empty()) {
        draw_text(image, std::max(8, (options.width - text_width(options.top_x_label, 1)) / 2), 60, options.top_x_label,
                  text_color, 1);
    }

    // Bottom x-axis title.
    draw_text(image, std::max(8, (options.width - text_width(options.x_label, 1)) / 2), options.height - 28,
              options.x_label, text_color, 1);

    // Left y-axis title.
    //
    // The current bitmap font is horizontal, so this remains placed at the
    // upper-left rather than rotated. We can add rotated glyph rendering later
    // if we want to match Kodak datasheets exactly.
    draw_text(image, 8, 48, options.y_label, text_color, 1);

    // Legend.
    int legend_y = 40;

    for (const auto& s : series) {
        if (s.curve == nullptr || !s.curve->valid()) {
            continue;
        }

        const float color[3] = { s.color[0], s.color[1], s.color[2] };

        const int x0 = options.width - 260;

        if (s.show_line) {
            draw_line_thick(image, x0, legend_y + 3, x0 + 28, legend_y + 3, color, 1);
        }
        else {
            draw_marker(image, x0 + 14, legend_y + 3, color, std::max(1, s.marker_radius));
        }

        draw_text(image, x0 + 38, legend_y, s.name, text_color, 1);

        legend_y += 16;
    }

    return image.write(filename);
}

bool
DiagramWriter::write_film_diagnostics(const std::string& output_image_filename, const FilmStock& stock,
                                      const SampledCurve& illuminant, const FilmProcessor::Settings& processor_settings,
                                      const FilmExposureBalance& balance)
{
    const std::string stem = output_stem(output_image_filename);

    bool success = true;

    // Spectral sensitivity.
    {
        PlotOptions options;

        options.title = stock.name() + " SPECTRAL SENSITIVITY";
        options.x_label = "WAVELENGTH NM";
        options.y_label = "LOG SENSITIVITY";

        const auto& s = stock.sensitivity();

        const std::vector<Series> series = {
            { "RED SENSITIVE CYAN FORMING", &s.red_sensitive_log, { { 1.0f, 0.25f, 0.25f } }, true, true, 2 },
            { "GREEN SENSITIVE MAGENTA FORMING", &s.green_sensitive_log, { { 0.25f, 1.0f, 0.25f } }, true, true, 2 },
            { "BLUE SENSITIVE YELLOW FORMING", &s.blue_sensitive_log, { { 0.25f, 0.55f, 1.0f } }, true, true, 2 }
        };

        success = write_plot(stem + "_spectral_sensitivity.png", series, options) && success;
    }

    // Characteristic curves.
    {
        PlotOptions options;

        options.title = stock.name() + " SENSITOMETRIC CURVES";

        // The CSV's native x coordinate is log10 exposure.
        //
        // Top axis:
        //     native log exposure in lux-seconds.
        //
        // Bottom axis:
        //     camera stops, using the calibration embodied by the source
        //     Verita diagram:
        //
        //       -2.915 logE -> -8 stops
        //       -0.515 logE ->  0 stops
        //        1.885 logE -> +8 stops
        //
        // which is exactly 0.300 log10 units per stop in the digitized source.
        options.top_x_label = "LOG EXPOSURE LUX-SECONDS";

        options.x_label = "CAMERA STOPS";

        options.y_label = "DENSITY";

        options.show_top_x_axis = true;

        options.top_x_scale = 1.0f;
        options.top_x_offset = 0.0f;

        options.bottom_x_scale = 1.0f / 0.300f;

        options.bottom_x_offset = 0.515f / 0.300f;

        // One bottom division per camera stop across -8 .. +8.
        options.x_divisions = 16;

        // Kodak-style top labels: left / middle / right.
        options.top_x_divisions = 2;

        // Preserve the physical source endpoints rather than padding them.
        options.x_padding_fraction = 0.0f;

        const auto& c = stock.characteristic();

        const std::vector<Series> series
            = { { "RED RECORD", &c.red_density, { { 1.0f, 0.25f, 0.25f } }, true, true, 2 },
                { "GREEN RECORD", &c.green_density, { { 0.25f, 1.0f, 0.25f } }, true, true, 2 },
                { "BLUE RECORD", &c.blue_density, { { 0.25f, 0.55f, 1.0f } }, true, true, 2 } };

        success = write_plot(stem + "_characteristic.png", series, options) && success;
    }

    // Illuminant.
    //
    // The yellow line is the exact wavelength grid used by FilmProcessor.
    // The source CSV samples inside that active range are overlaid as markers.
    {
        const SampledCurve simulation_illuminant
            = sample_curve_for_simulation(illuminant, processor_settings.wavelength_min_nm,
                                          processor_settings.wavelength_max_nm, processor_settings.wavelength_step_nm);

        const SampledCurve source_illuminant = crop_curve_to_range(illuminant, processor_settings.wavelength_min_nm,
                                                                   processor_settings.wavelength_max_nm);

        PlotOptions options;

        options.title = "VIRTUAL SCENE ILLUMINANT";

        options.subtitle
            = format_wavelength_metadata(processor_settings.wavelength_min_nm, processor_settings.wavelength_max_nm,
                                         processor_settings.wavelength_step_nm, simulation_illuminant.x.size());

        options.x_label = "WAVELENGTH NM";

        options.y_label = "NORMALIZED POWER";

        options.include_zero_y = true;

        // The active wavelength endpoints are physically meaningful.
        options.x_padding_fraction = 0.0f;

        // 20 nm divisions across 380-700 gives 16 intervals.
        const float active_range_nm = processor_settings.wavelength_max_nm - processor_settings.wavelength_min_nm;

        options.x_divisions = std::max(1, static_cast<int>(std::lround(active_range_nm / 20.0f)));

        const std::vector<Series> series
            = { { "SIMULATION SPD", &simulation_illuminant, { { 1.0f, 0.9f, 0.45f } }, true, false, 2 },
                { "SOURCE SAMPLES", &source_illuminant, { { 0.75f, 0.75f, 0.75f } }, false, true, 2 } };

        success = write_plot(stem + "_illuminant.png", series, options) && success;
    }

    // Film balance is a tiny 3-point curve. This is intentionally plotted
    // as a diagnostic rather than pretending the channels form a spectrum.
    {
        SampledCurve offsets;

        offsets.x = { 0.0f, 1.0f, 2.0f };

        const float log10_2 = std::log10(2.0f);

        offsets.y = { balance.red_log_offset / log10_2, balance.green_log_offset / log10_2,
                      balance.blue_log_offset / log10_2 };

        PlotOptions options;

        options.title = stock.name() + " FILM BALANCE R G B";
        options.x_label = "CHANNEL INDEX 0 R 1 G 2 B";
        options.y_label = "OFFSET STOPS";
        options.include_zero_y = true;

        const std::vector<Series> series = { { "FILM BALANCE", &offsets, { { 0.9f, 0.9f, 0.9f } }, true, false, 2 } };

        success = write_plot(stem + "_film_balance.png", series, options) && success;
    }

    return success;
}

bool
DiagramWriter::write_dye_model_diagnostics(const std::string& output_image_filename, const FilmStock& stock,
                                           const FilmDyeModel& dye_model)
{
    if (!dye_model.valid()) {
        return false;
    }

    const std::string stem = output_stem(output_image_filename);

    bool success = true;

    // ------------------------------------------------------------------
    // 1. Measured reference density data.
    // ------------------------------------------------------------------
    {
        PlotOptions options;

        options.title = stock.name() + " SPECTRAL DYE DENSITY REFERENCES";

        options.subtitle = "MEASURED KODAK DATA  MINIMUM / MIDSCALE NEUTRAL / DIFFERENCE";

        options.x_label = "WAVELENGTH NM";

        options.y_label = "DIFFUSE SPECTRAL DENSITY";

        options.x_padding_fraction = 0.0f;
        options.include_zero_y = true;

        const std::vector<Series> series = {
            { "MINIMUM DENSITY", &dye_model.minimum_density(), { { 0.65f, 0.65f, 0.65f } }, true, true, 2 },
            { "MIDSCALE NEUTRAL", &dye_model.midscale_neutral_density(), { { 1.0f, 1.0f, 1.0f } }, true, true, 2 },
            { "NEUTRAL MINUS MINIMUM", &dye_model.neutral_increment(), { { 1.0f, 0.85f, 0.25f } }, true, false, 2 }
        };

        success = write_plot(stem + "_dye_density_reference.png", series, options) && success;
    }

    // ------------------------------------------------------------------
    // 2. Experimental C/M/Y contribution estimate.
    //
    // These are NOT claimed to be isolated measured dye spectra. They are a
    // partition of the measured neutral density increment using only the
    // stock's own measured spectral-sensitivity curves as wavelength weights.
    // ------------------------------------------------------------------
    {
        PlotOptions options;

        options.title = stock.name() + " EXPERIMENTAL DYE CONTRIBUTION ESTIMATE";

        options.subtitle = "DERIVED ONLY FROM KODAK DENSITY + SENSITIVITY DATA";

        options.x_label = "WAVELENGTH NM";

        options.y_label = "DENSITY CONTRIBUTION";

        options.x_padding_fraction = 0.0f;
        options.include_zero_y = true;

        const std::vector<Series> series = {
            { "CYAN ESTIMATE", &dye_model.cyan_contribution(), { { 0.25f, 0.9f, 1.0f } }, true, false, 2 },
            { "MAGENTA ESTIMATE", &dye_model.magenta_contribution(), { { 1.0f, 0.35f, 0.85f } }, true, false, 2 },
            { "YELLOW ESTIMATE", &dye_model.yellow_contribution(), { { 1.0f, 0.9f, 0.25f } }, true, false, 2 },
            { "MEASURED NEUTRAL INCREMENT", &dye_model.neutral_increment(), { { 0.9f, 0.9f, 0.9f } }, true, false, 2 },
            { "RECONSTRUCTED INCREMENT", &dye_model.reconstructed_increment(), { { 0.45f, 1.0f, 0.45f } }, true, false, 2 }
        };

        success = write_plot(stem + "_dye_basis_estimate.png", series, options) && success;
    }

    // ------------------------------------------------------------------
    // 3. Reconstruction residual.
    //
    // The residual should be numerically near zero wherever at least one
    // measured sensitivity record exists, because the contributions are
    // normalized to partition the measured increment. This validates the
    // implementation, not the uniqueness of the physical dye solution.
    // ------------------------------------------------------------------
    {
        PlotOptions options;

        options.title = stock.name() + " DYE MODEL RECONSTRUCTION RESIDUAL";

        options.subtitle = "RECONSTRUCTED MIDSCALE MINUS MEASURED MIDSCALE";

        options.x_label = "WAVELENGTH NM";

        options.y_label = "DENSITY ERROR";

        options.x_padding_fraction = 0.0f;
        options.include_zero_y = true;

        const std::vector<Series> series
            = { { "RESIDUAL", &dye_model.residual(), { { 1.0f, 0.5f, 0.25f } }, true, true, 2 } };

        success = write_plot(stem + "_dye_basis_residual.png", series, options) && success;
    }


    // ------------------------------------------------------------------
    // 4. Calibrated per-record spectral-density basis.
    //
    // These curves are the neutral-state C/M/Y contributions divided by the
    // developed record-density increments at the Kodak 0-stop calibration
    // point (logE = -0.515). They are therefore the bridge used to synthesize
    // an approximate wavelength-dependent negative density from arbitrary
    // developed R/G/B record densities.
    // ------------------------------------------------------------------
    {
        PlotOptions options;

        options.title = stock.name() + " CALIBRATED SPECTRAL DYE BASIS";

        options.subtitle = "DENSITY CONTRIBUTION PER UNIT DEVELOPED RECORD DENSITY";

        options.x_label = "WAVELENGTH NM";

        options.y_label = "SPECTRAL DENSITY PER RECORD DENSITY";

        options.x_padding_fraction = 0.0f;
        options.include_zero_y = true;

        const std::vector<Series> series = { { "CYAN BASIS PER RED RECORD",
                                               &dye_model.cyan_basis_per_record_density(),
                                               { { 0.25f, 0.9f, 1.0f } },
                                               true,
                                               false,
                                               2 },
                                             { "MAGENTA BASIS PER GREEN RECORD",
                                               &dye_model.magenta_basis_per_record_density(),
                                               { { 1.0f, 0.35f, 0.85f } },
                                               true,
                                               false,
                                               2 },
                                             { "YELLOW BASIS PER BLUE RECORD",
                                               &dye_model.yellow_basis_per_record_density(),
                                               { { 1.0f, 0.9f, 0.25f } },
                                               true,
                                               false,
                                               2 } };

        success = write_plot(stem + "_dye_basis_calibrated.png", series, options) && success;
    }

    // ------------------------------------------------------------------
    // 5. Calibration residual.
    //
    // This validates that the per-record basis reproduces the captured Kodak
    // midscale-neutral spectrum at the selected sensitometric reference.
    // ------------------------------------------------------------------
    {
        PlotOptions options;

        options.title = stock.name() + " DYE BASIS CALIBRATION RESIDUAL";

        options.subtitle = "CALIBRATED SPECTRAL NEGATIVE MINUS MEASURED MIDSCALE NEUTRAL";

        options.x_label = "WAVELENGTH NM";

        options.y_label = "DENSITY ERROR";

        options.x_padding_fraction = 0.0f;
        options.include_zero_y = true;

        const std::vector<Series> series = {
            { "CALIBRATION RESIDUAL", &dye_model.calibration_residual(), { { 1.0f, 0.55f, 0.25f } }, true, true, 2 }
        };

        success = write_plot(stem + "_dye_basis_calibration_residual.png", series, options) && success;
    }

    // ------------------------------------------------------------------
    // 6. Neutral spectral-density ladder.
    //
    // Use the source sensitometric mapping of 0.300 log10 exposure units per
    // camera stop and synthesize the negative spectrum at five neutral
    // exposures around the measured midscale-neutral calibration point.
    // ------------------------------------------------------------------
    {
        const float reference_log_exposure = dye_model.diagnostics().calibration_log_exposure;

        const float log_exposure_per_stop = 0.300f;

        const SampledCurve density_m4 = dye_model.synthesize_neutral_density(stock, reference_log_exposure
                                                                                        - 4.0f * log_exposure_per_stop);

        const SampledCurve density_m2 = dye_model.synthesize_neutral_density(stock, reference_log_exposure
                                                                                        - 2.0f * log_exposure_per_stop);

        const SampledCurve density_0 = dye_model.synthesize_neutral_density(stock, reference_log_exposure);

        const SampledCurve density_p2 = dye_model.synthesize_neutral_density(stock, reference_log_exposure
                                                                                        + 2.0f * log_exposure_per_stop);

        const SampledCurve density_p4 = dye_model.synthesize_neutral_density(stock, reference_log_exposure
                                                                                        + 4.0f * log_exposure_per_stop);

        PlotOptions options;

        options.title = stock.name() + " SYNTHESIZED NEUTRAL SPECTRAL DENSITY";

        options.subtitle = "EXPERIMENTAL NEGATIVE DENSITY LADDER  -4 -2 0 +2 +4 STOPS";

        options.x_label = "WAVELENGTH NM";

        options.y_label = "DIFFUSE SPECTRAL DENSITY";

        options.x_padding_fraction = 0.0f;
        options.include_zero_y = true;

        const std::vector<Series> series = { { "-4 STOPS", &density_m4, { { 0.45f, 0.45f, 0.45f } }, true, false, 2 },
                                             { "-2 STOPS", &density_m2, { { 0.65f, 0.65f, 0.65f } }, true, false, 2 },
                                             { "0 STOPS", &density_0, { { 1.00f, 1.00f, 1.00f } }, true, false, 2 },
                                             { "+2 STOPS", &density_p2, { { 0.80f, 0.85f, 1.00f } }, true, false, 2 },
                                             { "+4 STOPS", &density_p4, { { 0.55f, 0.65f, 1.00f } }, true, false, 2 } };

        success = write_plot(stem + "_negative_spectral_density_ladder.png", series, options) && success;
    }

    // ------------------------------------------------------------------
    // 7. Neutral transmittance ladder.
    //
    // This is the quantity the printer/scanner stage will actually consume:
    //
    //     T(lambda) = 10^(-D(lambda))
    // ------------------------------------------------------------------
    {
        const float reference_log_exposure = dye_model.diagnostics().calibration_log_exposure;

        const float log_exposure_per_stop = 0.300f;

        const SampledCurve transmission_m4
            = dye_model.synthesize_neutral_transmittance(stock, reference_log_exposure - 4.0f * log_exposure_per_stop);

        const SampledCurve transmission_0 = dye_model.synthesize_neutral_transmittance(stock, reference_log_exposure);

        const SampledCurve transmission_p4
            = dye_model.synthesize_neutral_transmittance(stock, reference_log_exposure + 4.0f * log_exposure_per_stop);

        PlotOptions options;

        options.title = stock.name() + " SYNTHESIZED NEGATIVE TRANSMITTANCE";

        options.subtitle = "T LAMBDA = 10^-D LAMBDA   NEUTRAL -4 / 0 / +4 STOPS";

        options.x_label = "WAVELENGTH NM";

        options.y_label = "TRANSMITTANCE";

        options.x_padding_fraction = 0.0f;
        options.include_zero_y = true;

        const std::vector<Series> series
            = { { "-4 STOPS", &transmission_m4, { { 0.65f, 0.65f, 0.65f } }, true, false, 2 },
                { "0 STOPS", &transmission_0, { { 1.00f, 1.00f, 1.00f } }, true, false, 2 },
                { "+4 STOPS", &transmission_p4, { { 0.55f, 0.70f, 1.00f } }, true, false, 2 } };

        success = write_plot(stem + "_negative_transmittance_ladder.png", series, options) && success;
    }

    return success;
}


bool
DiagramWriter::write_print_stock_source_diagnostics(const std::string& output_image_filename,
                                                    const PrintFilmStock& stock)
{
    if (!stock.valid()) {
        return false;
    }

    const std::string stem = output_stem(output_image_filename);

    bool success = true;

    // ------------------------------------------------------------------
    // 1. Kodak Vision 2383/3383 sensitometric curves.
    // Raw digitized source: log exposure -> Status A density.
    // ------------------------------------------------------------------
    {
        const auto& c = stock.characteristic();

        PlotOptions options;

        options.title = stock.name() + " SOURCE SENSITOMETRIC CURVES";
        options.subtitle = "DIGITIZED KODAK SOURCE DATA  STATUS A";
        options.x_label = "LOG EXPOSURE LUX-SECONDS";
        options.y_label = "DENSITY";

        options.has_x_range = true;
        options.x_min = -1.0f;
        options.x_max = 2.7f;

        options.has_y_range = true;
        options.y_min = 0.0f;
        options.y_max = 4.2f;

        options.x_divisions = 8;
        options.y_divisions = 8;

        const std::vector<Series> series
            = { { "RED RECORD", &c.red_density, { { 1.0f, 0.25f, 0.25f } }, true, true, 2 },
                { "GREEN RECORD", &c.green_density, { { 0.25f, 1.0f, 0.25f } }, true, true, 2 },
                { "BLUE RECORD", &c.blue_density, { { 0.25f, 0.55f, 1.0f } }, true, true, 2 } };

        success = write_plot(stem + "_2383_source_sensitometric.png", series, options) && success;
    }

    // ------------------------------------------------------------------
    // 2. Kodak Vision 2383/3383 spectral sensitivity.
    //
    // The two lower-left traces are intentionally shown as unresolved
    // auxiliary source traces rather than silently assigning them to a layer.
    // ------------------------------------------------------------------
    {
        const auto& s = stock.sensitivity();

        PlotOptions options;

        options.title = stock.name() + " SOURCE SPECTRAL SENSITIVITY";
        options.subtitle = "DIGITIZED KODAK SOURCE DATA  AUXILIARY TRACES PRESERVED";
        options.x_label = "WAVELENGTH NM";
        options.y_label = "LOG SENSITIVITY";

        options.has_x_range = true;
        options.x_min = 250.0f;
        options.x_max = 750.0f;

        options.has_y_range = true;
        options.y_min = -3.0f;
        options.y_max = 1.0f;

        options.x_divisions = 10;
        options.y_divisions = 8;

        const std::vector<Series> series
            = { { "YELLOW FORMING", &s.yellow_forming_log, { { 1.0f, 0.9f, 0.25f } }, true, true, 2 },
                { "MAGENTA FORMING", &s.magenta_forming_log, { { 1.0f, 0.35f, 0.85f } }, true, true, 2 },
                { "CYAN FORMING", &s.cyan_forming_log, { { 0.25f, 0.9f, 1.0f } }, true, true, 2 },
                { "AUXILIARY TRACE A", &s.auxiliary_trace_a_log, { { 0.75f, 0.75f, 0.75f } }, true, true, 2 },
                { "AUXILIARY TRACE B", &s.auxiliary_trace_b_log, { { 0.55f, 0.55f, 0.55f } }, true, true, 2 } };

        success = write_plot(stem + "_2383_source_spectral_sensitivity.png", series, options) && success;
    }

    // ------------------------------------------------------------------
    // 3. Kodak Vision 2383/3383 spectral dye-density curves.
    // Unlike the negative source, these are independently digitized C/M/Y
    // print-dye curves plus Kodak's visual-neutral reference.
    // ------------------------------------------------------------------
    {
        const auto& d = stock.dye_density();

        PlotOptions options;

        options.title = stock.name() + " SOURCE SPECTRAL DYE DENSITY";
        options.subtitle = "DIGITIZED KODAK SOURCE DATA  C M Y + VISUAL NEUTRAL";
        options.x_label = "WAVELENGTH NM";
        options.y_label = "DIFFUSE SPECTRAL DENSITY";

        options.has_x_range = true;
        options.x_min = 250.0f;
        options.x_max = 850.0f;

        options.has_y_range = true;
        options.y_min = 0.0f;
        options.y_max = 1.4f;

        options.x_divisions = 12;
        options.y_divisions = 7;

        const std::vector<Series> series
            = { { "VISUAL NEUTRAL", &d.visual_neutral_density, { { 1.0f, 1.0f, 1.0f } }, true, true, 2 },
                { "CYAN", &d.cyan_density, { { 0.25f, 0.9f, 1.0f } }, true, true, 2 },
                { "MAGENTA", &d.magenta_density, { { 1.0f, 0.35f, 0.85f } }, true, true, 2 },
                { "YELLOW", &d.yellow_density, { { 1.0f, 0.9f, 0.25f } }, true, true, 2 } };

        success = write_plot(stem + "_2383_source_spectral_dye_density.png", series, options) && success;
    }

    // ------------------------------------------------------------------
    // 4. Kodak Vision 2383/3383 MTF.
    // The Kodak source graph uses logarithmic frequency and response axes.
    // ------------------------------------------------------------------
    {
        const auto& m = stock.mtf();

        PlotOptions options;

        options.title = stock.name() + " SOURCE MODULATION TRANSFER FUNCTION";
        options.subtitle = "DIGITIZED KODAK SOURCE DATA  STATUS A  35 PERCENT TARGET";
        options.x_label = "SPATIAL FREQUENCY CYCLES/MM";
        options.y_label = "RESPONSE PERCENT";

        options.has_x_range = true;
        options.x_min = 1.0f;
        options.x_max = 600.0f;

        options.has_y_range = true;
        options.y_min = 1.0f;
        options.y_max = 200.0f;

        options.log_x = true;
        options.log_y = true;

        options.x_divisions = 9;
        options.y_divisions = 8;

        const std::vector<Series> series
            = { { "RED", &m.red_response_percent, { { 1.0f, 0.25f, 0.25f } }, true, true, 2 },
                { "GREEN", &m.green_response_percent, { { 0.25f, 1.0f, 0.25f } }, true, true, 2 },
                { "BLUE", &m.blue_response_percent, { { 0.25f, 0.55f, 1.0f } }, true, true, 2 } };

        success = write_plot(stem + "_2383_source_mtf.png", series, options) && success;
    }

    // ------------------------------------------------------------------
    // 5a. Density traces from the Kodak diffuse-RMS-granularity graph.
    // These use the graph's left linear Density axis.
    // ------------------------------------------------------------------
    {
        const auto& g = stock.granularity();

        PlotOptions options;

        options.title = stock.name() + " SOURCE GRANULARITY DENSITY TRACES";
        options.subtitle = "LEFT AXIS OF THE KODAK DIFFUSE RMS GRANULARITY GRAPH";
        options.x_label = "LOG EXPOSURE LUX-SECONDS";
        options.y_label = "DENSITY";

        options.has_x_range = true;
        options.x_min = 0.0f;
        options.x_max = 3.0f;

        options.has_y_range = true;
        options.y_min = 0.0f;
        options.y_max = 4.0f;

        options.x_divisions = 6;
        options.y_divisions = 8;

        const std::vector<Series> series
            = { { "RED DENSITY", &g.red_density, { { 1.0f, 0.25f, 0.25f } }, true, true, 2 },
                { "GREEN DENSITY", &g.green_density, { { 0.25f, 1.0f, 0.25f } }, true, true, 2 },
                { "BLUE DENSITY", &g.blue_density, { { 0.25f, 0.55f, 1.0f } }, true, true, 2 } };

        success = write_plot(stem + "_2383_source_granularity_density.png", series, options) && success;
    }

    // ------------------------------------------------------------------
    // 5b. RMS granularity traces from the same Kodak graph.
    // Kodak's right-hand RMS scale is logarithmic.
    // Keeping this separate avoids mixing two y-axis coordinate systems in
    // the generic plotter while still validating every captured source value.
    // ------------------------------------------------------------------
    {
        const auto& g = stock.granularity();

        PlotOptions options;

        options.title = stock.name() + " SOURCE DIFFUSE RMS GRANULARITY";
        options.subtitle = "RIGHT LOGARITHMIC AXIS OF THE KODAK GRANULARITY GRAPH";
        options.x_label = "LOG EXPOSURE LUX-SECONDS";
        options.y_label = "DIFFUSE RMS GRANULARITY";

        options.has_x_range = true;
        options.x_min = 0.0f;
        options.x_max = 3.0f;

        options.has_y_range = true;
        options.y_min = 0.001f;
        options.y_max = 0.100f;

        options.log_y = true;

        options.x_divisions = 6;
        options.y_divisions = 8;

        const std::vector<Series> series = { { "RED RMS", &g.red_rms, { { 1.0f, 0.25f, 0.25f } }, true, true, 2 },
                                             { "GREEN RMS", &g.green_rms, { { 0.25f, 1.0f, 0.25f } }, true, true, 2 },
                                             { "BLUE RMS", &g.blue_rms, { { 0.25f, 0.55f, 1.0f } }, true, true, 2 } };

        success = write_plot(stem + "_2383_source_granularity_rms.png", series, options) && success;
    }

    return success;
}
