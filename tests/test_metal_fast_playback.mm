// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

// Metal split-cache rendering (FilmvizOfxRenderSettings::fast_playback, always used by the OFX
// plug-in) against exact rendering on the ARRI LogC3 reference frames. Checks the measured error
// bounds, that the split cache actually engages, and that exact rendering is unaffected by using
// it (same processor before/after, and a fresh processor). test_metal_exact_regression pins the
// exact path itself.

#include "ofx/filmvizdirectmetalprocessor.h"

#import <Metal/Metal.h>

#include <OpenImageIO/imagebuf.h>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

namespace {

struct Case {
    const char* negative;
    const char* print;
    float exposure;
    bool grain;
    bool halation;
    float push_pull = 0.0f;
    float printer_light_master = 0.0f;
};

// Measured on the same frames: absolute display error <= 0.0024 for printed stocks at standard
// printer lights (2383, 2393, 5386, 2302), up to 0.0036 (99.9% within 0.0027) at printer light
// master -8, and relative error (|difference| / max(1, |exact|)) <= 0.006 for unprinted negatives
// whose output exceeds display white. Bounds leave margin for other GPUs and sampling.
constexpr float relative_bound = 0.01f;
constexpr float p999_bound = 0.004f;

bool
load_frame(const std::string& path, int width, int height, std::vector<float>& pixels)
{
    OIIO::ImageBuf image(path);

    if (!image.read(0, 0, true, OIIO::TypeDesc::FLOAT) || image.nchannels() < 3)
        return false;

    const auto& spec = image.spec();
    std::vector<float> raw(std::size_t(spec.width) * spec.height * spec.nchannels);

    if (!image.get_pixels(image.roi(), OIIO::TypeDesc::FLOAT, raw.data()))
        return false;

    pixels.assign(std::size_t(width) * height * 4u, 1.0f);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const int sx = x * spec.width / width, sy = y * spec.height / height;
            for (int c = 0; c < 3; ++c)
                pixels[(std::size_t(y) * width + x) * 4u + c]
                    = raw[(std::size_t(sy) * spec.width + sx) * spec.nchannels + c];
        }
    return true;
}

}  // namespace

int
main()
{
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();

    if (!device) {
        std::cout << "Metal unavailable; fast playback test skipped\n";
        return 77;
    }

    id<MTLCommandQueue> queue = [device newCommandQueue];
    const std::string resources = FILMVIZ_TEST_RESOURCE_DIR;
    const int width = 640, height = 360;
    const char* frames[] = { "ARRI_jonas.dpx", "ARRi_horse.dpx" };
    const Case cases[] = {
        { "verita-200d", "kodak-2383", 0.0f, false, false },
        { "verita-200d", "kodak-2383", 2.0f, false, false },
        { "verita-200d", "kodak-2383", -2.0f, false, false },
        { "vision200t5274", "kodak-2383", 0.0f, false, false },
        { "exr-50d-5245", "kodak-2383", 0.0f, false, false },
        { "verita-200d", "none", 2.0f, false, false },
        { "ekt100d5285", "none", 0.0f, false, false },
        { "double-x-5222", "kodak-2302", 0.0f, false, false },
        { "verita-200d", "kodak-2383", 0.0f, true, false },
        { "verita-200d", "kodak-2383", 0.0f, false, true },
        { "verita-200d", "kodak-2383", 0.0f, false, false, 2.0f },
        { "verita-200d", "kodak-2383", 0.0f, false, false, -3.0f },
        // Status-A print coordinate stocks: print calibration is also tabulated.
        { "verita-200d", "kodak-2393", 0.0f, false, false },
        { "verita-200d", "kodak-2393", 2.0f, false, false },
        { "verita-200d", "kodak-2393", -2.0f, false, false },
        { "vision200t5274", "kodak-2393", 0.0f, false, false },
        { "verita-200d", "kodak-2393", 0.0f, true, false },
        { "verita-200d", "kodak-2393", 0.0f, false, false, 0.0f, 8.0f },
        { "verita-200d", "kodak-2393", 0.0f, false, false, 0.0f, -8.0f },
        { "verita-200d", "exrprint5386", 0.0f, false, false },
        { "exr-50d-5245", "exrprint5386", 2.0f, false, false },
    };

    bool passed = true;

    for (const char* frame : frames) {
        std::vector<float> pixels;

        if (!load_frame(resources + "/references/images/" + frame, width, height, pixels)) {
            std::cerr << "could not read reference frame " << frame << '\n';
            return 1;
        }

        const std::size_t bytes = pixels.size() * sizeof(float);
        id<MTLBuffer> source_buffer = [device newBufferWithBytes:pixels.data()
                                                          length:bytes
                                                         options:MTLResourceStorageModeShared];
        id<MTLBuffer> destination_buffer = [device newBufferWithLength:bytes options:MTLResourceStorageModeShared];
        FilmvizOfxMetalFrame input, output;

        input.x2 = output.x2 = width;
        input.y2 = output.y2 = height;
        input.row_bytes = output.row_bytes = static_cast<std::ptrdiff_t>(width * 4u * sizeof(float));
        input.buffer = (__bridge void*)source_buffer;
        output.buffer = (__bridge void*)destination_buffer;

        for (const Case& test : cases) {
            FilmvizOfxRenderSettings settings;

            settings.negative_profile = test.negative;
            settings.print_profile = test.print;
            settings.exposure_stops = test.exposure;
            settings.push_pull_stops = test.push_pull;
            settings.printer_light_master = test.printer_light_master;
            settings.input_profile = 0;
            settings.output_profile = 1;
            settings.grain_enabled = test.grain;
            settings.negative_grain = test.grain ? 1.0f : 0.0f;
            settings.print_grain = test.grain ? 1.0f : 0.0f;
            settings.halation_enabled = test.halation;
            settings.halation_strength = test.halation ? 0.5f : 0.0f;

            FilmvizDirectMetalProcessor renderer;
            std::string error;
            const auto render = [&](bool fast, FilmvizDirectMetalProcessor& processor, std::vector<float>& result) {
                settings.fast_playback = fast;
                if (!processor.configure(settings, resources, (__bridge void*)queue, error)
                    || !processor.render(settings, (__bridge void*)queue, input, output, 0, 0, width, height, 0.0,
                                         error))
                    return false;
                id<MTLCommandBuffer> fence = [queue commandBuffer];
                [fence commit];
                [fence waitUntilCompleted];
                const float* data = static_cast<const float*>(destination_buffer.contents);
                result.assign(data, data + pixels.size());
                return true;
            };

            std::vector<float> exact_before, fast, exact_after, exact_fresh;
            FilmvizDirectMetalProcessor fresh;

            if (!render(false, renderer, exact_before) || !render(true, renderer, fast)
                || !render(false, renderer, exact_after) || !render(false, fresh, exact_fresh)) {
                std::cerr << test.negative << '/' << test.print << ": " << error << '\n';
                return 1;
            }

            float relative = 0.0f;
            std::size_t changed = 0;
            std::vector<float> errors;

            errors.reserve(pixels.size() / 4u);
            for (std::size_t i = 0; i < pixels.size(); i += 4u) {
                float pixel = 0.0f, scale = 1.0f;
                for (int c = 0; c < 3; ++c) {
                    if (!std::isfinite(fast[i + c])) {
                        std::cerr << test.negative << '/' << test.print << ": non-finite fast output\n";
                        return 1;
                    }
                    pixel = std::max(pixel, std::abs(fast[i + c] - exact_before[i + c]));
                    scale = std::max(scale, std::abs(exact_before[i + c]));
                }
                relative = std::max(relative, pixel / scale);
                changed += pixel != 0.0f;
                errors.push_back(pixel);
            }
            std::nth_element(errors.begin(), errors.begin() + errors.size() * 999 / 1000, errors.end());
            const float p999 = errors[errors.size() * 999 / 1000];
            const bool unchanged = exact_before == exact_after && exact_before == exact_fresh;
            const bool engaged = changed > 0;
            const bool ok = relative <= relative_bound && p999 <= p999_bound && unchanged && engaged;

            std::cout << frame << ' ' << test.negative << '/' << test.print << " exposure=" << test.exposure
                      << (test.grain ? " grain" : "") << (test.halation ? " halation" : "")
                      << (test.push_pull != 0.0f ? " push_pull=" + std::to_string(test.push_pull) : std::string())
                      << (test.printer_light_master != 0.0f
                              ? " printer_light_master=" + std::to_string(test.printer_light_master)
                              : std::string())
                      << ": relative=" << relative << " p99.9=" << p999 << " changed=" << changed
                      << " exact_unchanged=" << (unchanged ? "yes" : "NO") << (ok ? "" : "  FAILED") << '\n';
            passed = passed && ok;
        }
    }

    std::cout << "Fast playback bounds: relative <= " << relative_bound << ", p99.9 <= " << p999_bound << '\n';
    return passed ? 0 : 1;
}
