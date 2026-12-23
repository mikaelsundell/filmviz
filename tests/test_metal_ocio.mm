// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "inputtransform.h"
#include "ocioconfig.h"
#include "ofx/filmvizdirectmetalprocessor.h"
#import <Metal/Metal.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <vector>

// Read the actual config parameters, then evaluate its two analytical
// operations independently in double. Neither CPU nor GPU OCIO is the oracle.
static std::function<std::array<double, 3>(const std::array<float, 3>&)>
logc3_reference(const std::string& resources)
{
    namespace OCIO = OCIO_NAMESPACE;
    auto space = FilmvizOCIO::catalog(resources).config->getColorSpace("ARRI LogC3 (EI800)");
    auto group = std::dynamic_pointer_cast<const OCIO::GroupTransform>(
        space->getTransform(OCIO::COLORSPACE_DIR_TO_REFERENCE));
    if (!group || group->getNumTransforms() != 2 || group->getDirection() != OCIO::TRANSFORM_DIR_FORWARD)
        throw std::runtime_error("LogC3 reference requires the config's analytical log/matrix group");
    auto log = std::dynamic_pointer_cast<const OCIO::LogCameraTransform>(group->getTransform(0));
    auto matrix = std::dynamic_pointer_cast<const OCIO::MatrixTransform>(group->getTransform(1));
    if (!log || !matrix || log->getDirection() != OCIO::TRANSFORM_DIR_INVERSE
        || matrix->getDirection() != OCIO::TRANSFORM_DIR_FORWARD)
        throw std::runtime_error("Unexpected LogC3 reference operations");
    double a[3], b[3], c[3], d[3], cut[3], slope[3], m[16], offset[4];
    log->getLinSideSlopeValue(a);
    log->getLinSideOffsetValue(b);
    log->getLogSideSlopeValue(c);
    log->getLogSideOffsetValue(d);
    log->getLinSideBreakValue(cut);
    const double base = log->getBase();
    if (!log->getLinearSlopeValue(slope))
        for (int i = 0; i < 3; ++i)
            slope[i] = c[i] * a[i] / (std::log(base) * (a[i] * cut[i] + b[i]));
    matrix->getMatrix(m);
    matrix->getOffset(offset);
    return [=](const std::array<float, 3>& rgb) {
        double linear[3];
        for (int i = 0; i < 3; ++i) {
            const double breakpoint = c[i] * std::log(a[i] * cut[i] + b[i]) / std::log(base) + d[i];
            const double linear_offset = breakpoint - slope[i] * cut[i];
            linear[i] = rgb[i] > breakpoint ? (std::pow(base, (rgb[i] - d[i]) / c[i]) - b[i]) / a[i]
                                            : (rgb[i] - linear_offset) / slope[i];
        }
        std::array<double, 3> result;
        for (int i = 0; i < 3; ++i) {
            result[i] = offset[i];
            for (int j = 0; j < 3; ++j)
                result[i] += m[4 * i + j] * linear[j];
        }
        return result;
    };
}

int
main()
{
    @autoreleasepool {
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        if (!device)
            return 77;
        id<MTLCommandQueue> queue = [device newCommandQueue];
        std::vector<std::array<float, 3>> probes;
        for (float r : { -.02f, 0.0f, .149657f, .149658144f, .149659f, .18f, .4f, .7f, 1.0f })
            for (float g : { 0.0f, .18f, .5f, .9f })
                for (float b : { 0.0f, .1f, .4f, .8f })
                    probes.push_back({ r, g, b });
        const std::size_t stride = (probes.size() + 3) * 4;
        std::vector<float> pixels(stride * 2, -99.0f);
        for (std::size_t i = 0; i < probes.size(); ++i) {
            for (int c = 0; c < 3; ++c)
                pixels[i * 4 + c] = probes[i][c];
            pixels[i * 4 + 3] = float(i % 7) / 7.0f;
        }
        id<MTLBuffer> source = [device newBufferWithBytes:pixels.data()
                                                   length:pixels.size() * sizeof(float)
                                                  options:MTLResourceStorageModeShared];
        id<MTLBuffer> destination = [device newBufferWithBytes:pixels.data()
                                                        length:pixels.size() * sizeof(float)
                                                       options:MTLResourceStorageModeShared];
        FilmvizOfxMetalFrame a, b;
        a.x1 = b.x1 = 7;
        a.y1 = b.y1 = 11;
        a.x2 = b.x2 = 7 + int(probes.size());
        a.y2 = b.y2 = 13;
        a.row_bytes = b.row_bytes = stride * sizeof(float);
        a.buffer = (__bridge void*)source;
        b.buffer = (__bridge void*)destination;
        FilmvizDirectMetalProcessor processor;
        processor.set_diagnostic_stage(6);
        const std::string resources = FILMVIZ_TEST_RESOURCE_DIR;
        const auto analytical = logc3_reference(resources);
        for (const char* name :
             { "ARRI LogC3 (EI800)", "ACES2065-1", "S-Log3 S-Gamut3.Cine", "ACEScg", "sRGB Encoded Rec.709 (sRGB)" }) {
            InputTransform::Encoding encoding;
            if (!InputTransform::parse_encoding(name, encoding, resources))
                return 1;
            FilmvizOfxRenderSettings settings;
            settings.input_profile = int(encoding);
            settings.output_profile = 0;
            InputTransform cpu(encoding, resources);
            std::string error;
            if (!processor.configure(settings, resources, (__bridge void*)queue, error)
                || !processor.render(settings, (__bridge void*)queue, a, b, 7, 11, a.x2, 12, 0, error)) {
                std::cerr << name << ": " << error << '\n';
                return 1;
            }
            const bool expected_gpu = std::string(name) != "sRGB Encoded Rec.709 (sRGB)";
            if (processor.uses_gpu_input() != expected_gpu)
                return 1;
            id<MTLCommandBuffer> fence = [queue commandBuffer];
            [fence commit];
            [fence waitUntilCompleted];
            const float* actual = static_cast<const float*>(destination.contents);
            float worst = 0;
            double analytical_worst = 0;
            for (std::size_t i = 0; i < probes.size(); ++i) {
                const auto expected = cpu.to_ap0(probes[i]);
                if (std::string(name) == "ARRI LogC3 (EI800)") {
                    const auto reference = analytical(probes[i]);
                    for (int c = 0; c < 3; ++c)
                        analytical_worst = std::max(analytical_worst, std::abs(actual[i * 4 + c] - reference[c])
                                                                          / std::max(1.0, std::abs(reference[c])));
                }
                for (int c = 0; c < 3; ++c) {
                    if (!std::isfinite(actual[i * 4 + c]))
                        return 1;
                    worst = std::max(worst,
                                     std::abs(actual[i * 4 + c] - expected[c]) / std::max(1.0f, std::abs(expected[c])));
                }
                if (actual[i * 4 + 3] != pixels[i * 4 + 3])
                    return 1;
            }
            for (std::size_t i = probes.size() * 4; i < pixels.size(); ++i)
                if (actual[i] != pixels[i])
                    return 1;
            std::cout << name << " scaled input error=" << worst << '\n';
            std::cout << "independent analytical input error=" << analytical_worst << '\n';
            if (worst > 1e-5f || analytical_worst > 1e-5)
                return 1;
        }
        // Revisit specialized grain variants after changing live exposure. This
        // catches stale specialization, scratch-buffer reuse and alpha/padding writes.
        processor.set_diagnostic_stage(0);
        std::vector<std::vector<float>> saved(4);
        for (int mask : { 0, 1, 2, 3, 0, 3, 2, 1 }) {
            FilmvizOfxRenderSettings settings;
            settings.input_profile = 0;
            settings.output_profile = 1;
            settings.negative_profile = "verita-200d";
            settings.print_profile = "kodak-2383";
            settings.exposure_stops = .75f;
            settings.grain_enabled = mask != 0;
            settings.negative_grain = mask & 1 ? 1.0f : 0.0f;
            settings.print_grain = mask & 2 ? 1.0f : 0.0f;
            std::string error;
            if (!processor.configure(settings, resources, (__bridge void*)queue, error)
                || !processor.render(settings, (__bridge void*)queue, a, b, 7, 11, a.x2, 12, 2, error)) {
                std::cerr << "grain mask " << mask << ": " << error << '\n';
                return 1;
            }
            id<MTLCommandBuffer> fence = [queue commandBuffer];
            [fence commit];
            [fence waitUntilCompleted];
            const float* actual = static_cast<const float*>(destination.contents);
            for (std::size_t i = 0; i < probes.size() * 4; ++i)
                if (!std::isfinite(actual[i]) || (i % 4 == 3 && actual[i] != pixels[i]))
                    return 1;
            for (std::size_t i = probes.size() * 4; i < pixels.size(); ++i)
                if (actual[i] != pixels[i])
                    return 1;
            const std::vector<float> result(actual, actual + pixels.size());
            if (saved[mask].empty())
                saved[mask] = result;
            else if (saved[mask] != result)
                return 1;
        }
        for (int mask = 1; mask < 4; ++mask)
            if (saved[mask] == saved[0])
                return 1;
    }
}
