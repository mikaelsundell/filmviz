// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "ofx/filmvizdirectmetalprocessor.h"
#include "rgb2spec_reference.h"
#import <Metal/Metal.h>
#include <algorithm>
#include <array>
#include <cstring>
#include <iostream>
#include <limits>
#include <memory>
#include <vector>

int
main()
{
    @autoreleasepool {
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        if (!device)
            return 77;
        const std::string resources = FILMVIZ_TEST_RESOURCE_DIR;
        std::unique_ptr<RGB2Spec, decltype(&rgb2spec_free)> model(
            rgb2spec_load((resources + "/spectral/reconstruction/ACES2065_1.spec").c_str()), rgb2spec_free);
        if (!model || !model->nfine)
            return 1;
        std::vector<std::array<float, 3>> probes;
        for (int r = 0; r <= 8; ++r)
            for (int g = 0; g <= 8; ++g)
                for (int b = 0; b <= 8; ++b)
                    probes.push_back({ r / 8.0f, g / 8.0f, b / 8.0f });
        for (float v : { -.1f, 0.0f, 1e-5f, .01f, .18f, 1.0f, 16.0f })
            probes.push_back({ v, v, v });
        for (auto v : { std::array<float, 3> { -1, .18f, 2 }, { 4, .01f, .02f }, { .01f, 4, .02f }, { .01f, .02f, 4 } })
            probes.push_back(v);
        std::vector<float> pixels(probes.size() * 4, 1);
        for (std::size_t i = 0; i < probes.size(); ++i)
            std::copy(probes[i].begin(), probes[i].end(), pixels.begin() + i * 4);
        id<MTLCommandQueue> queue = [device newCommandQueue];
        id<MTLBuffer> source = [device newBufferWithBytes:pixels.data()
                                                   length:pixels.size() * sizeof(float)
                                                  options:MTLResourceStorageModeShared];
        id<MTLBuffer> destination = [device newBufferWithLength:pixels.size() * sizeof(float)
                                                        options:MTLResourceStorageModeShared];
        FilmVizOfxMetalFrame a, b;
        a.x2 = b.x2 = int(probes.size());
        a.y2 = b.y2 = 1;
        a.row_bytes = b.row_bytes = pixels.size() * sizeof(float);
        a.buffer = (__bridge void*)source;
        b.buffer = (__bridge void*)destination;
        FilmVizDirectMetalProcessor processor;
        FilmVizOfxRenderSettings settings;
        settings.input_profile = 1;
        settings.output_profile = 0;
        std::string error;
        if (!processor.configure(settings, resources, (__bridge void*)queue, error)) {
            std::cerr << error << '\n';
            return 1;
        }
        std::vector<float> packets[2];
        for (int pass = 0; pass < 2; ++pass) {
            processor.set_diagnostic_stage(pass ? 5 : 4);
            if (!processor.render(settings, (__bridge void*)queue, a, b, 0, 0, a.x2, 1, 0, error)) {
                std::cerr << error << '\n';
                return 1;
            }
            id<MTLCommandBuffer> fence = [queue commandBuffer];
            [fence commit];
            [fence waitUntilCompleted];
            const float* values = static_cast<const float*>(destination.contents);
            packets[pass].assign(values, values + pixels.size());
        }
        unsigned improved = 0;
        double worst_increase = 0, worst_step = 0;
        for (std::size_t i = 0; i < probes.size(); ++i) {
            const auto rgb = probes[i];
            const float luminance = .34396645f * rgb[0] + .72816610f * rgb[1] - .07213255f * rgb[2];
            const float peak = std::max({ rgb[0], rgb[1], rgb[2], 0.0f });
            const float candidate = luminance > 0 ? luminance / .18f : peak;
            const float scene = std::isfinite(candidate) && candidate > 0 ? candidate : (peak > 0 ? peak : 1.0f);
            const float scale = std::max(1.0f, std::max({ rgb[0] / scene, rgb[1] / scene, rgb[2] / scene }));
            Rgb2SpecReference::RGB target;
            for (int c = 0; c < 3; ++c)
                target[c] = std::clamp(rgb[c] / scene / scale, 0.0f, 1.0f);
            float* lookup = packets[0].data() + i * 4;
            float* refined = packets[1].data() + i * 4;
            const double before = Rgb2SpecReference::cost(*model, lookup, target);
            const double after = Rgb2SpecReference::cost(*model, refined, target);
            const double allowance = 64 * std::numeric_limits<float>::epsilon() * (1 + before);
            worst_increase = std::max(worst_increase, (after - before) / (1 + before));
            if (after > before + allowance) {
                std::cerr << "Independent forward error increased at " << i << ": " << before << " -> " << after
                          << '\n';
                return 1;
            }
            improved += after < before - allowance;
            if (target[0] == target[1] && target[1] == target[2] && std::memcmp(lookup, refined, 3 * sizeof(float)))
                return 1;
            if (lookup[3] != 1 || refined[3] != 1)
                return 1;
            for (float nm = 360; nm <= 830; nm += 1) {
                const double change = std::abs(rgb2spec_eval_precise(lookup, nm) - rgb2spec_eval_precise(refined, nm));
                worst_step = std::max(worst_step, change);
                if (!std::isfinite(change) || change > .501)
                    return 1;
            }
        }
        if (!improved)
            return 1;
        std::cout << probes.size() << " independent Metal forward checks; improved=" << improved
                  << " normalized cost increase=" << worst_increase << " spectral step=" << worst_step << '\n';
    }
}
