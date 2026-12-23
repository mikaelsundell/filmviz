// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "filmpipeline.h"
#include "filmvizdirectmetalprocessor.h"
#include "inputtransform.h"
#import <Metal/Metal.h>
#include <OpenImageIO/imagebuf.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

// Exercises the production backend with host-owned buffers. The completion
// fence is inside every sample: enqueue latency alone is not render throughput.
int
main(int argc, char** argv)
{
    @autoreleasepool {
        int width = 1920, height = 1080, runs = 5, warmup = 2, stage = 0;
        std::string resources = "resources", input, snapshot, input_snapshot, report, reference;
        bool grain = false, fast_playback = false;
        std::string negative = "verita-200d", printing = "kodak-2383", probes;
        float exposure = 0, halation = 0, mtf = 0, lens_blur = 0, lens_bloom = 0, lens_vignette = 0;
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--help") {
                std::cout << "filmviz_metal_benchmark [--width N --height N --runs N --warmup N] [--grain]\n"
                             "  [--resources DIR --input-image FILE --report JSON --snapshot RGBA]\n"
                             "  [--negative STOCK --print STOCK --exposure EV --cpu-probes XY_JSON]\n"
                             "  [--input-snapshot RGBA --reference RGBA] (strict 1e-5 difference gate) [--stage 0..6]\n"
                             "  [--fast-playback] (split-cache tables as used by the OFX plug-in; not exact)\n"
                             "  [--halation STRENGTH --mtf AMOUNT] (negative and print MTF)\n"
                             "  [--lens-blur PX --lens-bloom STRENGTH --lens-vignette STOPS] (enable optical effects)\n";
                return 0;
            }
            if (arg == "--grain") {
                grain = true;
                continue;
            }
            if (arg == "--fast-playback") {
                fast_playback = true;
                continue;
            }
            if (i + 1 == argc) {
                std::cerr << "Missing option value\n";
                return 2;
            }
            const std::string value = argv[++i];
            if (arg == "--width")
                width = std::stoi(value);
            else if (arg == "--height")
                height = std::stoi(value);
            else if (arg == "--runs")
                runs = std::stoi(value);
            else if (arg == "--warmup")
                warmup = std::stoi(value);
            else if (arg == "--stage")
                stage = std::stoi(value);
            else if (arg == "--negative")
                negative = value;
            else if (arg == "--print")
                printing = value;
            else if (arg == "--exposure")
                exposure = std::stof(value);
            else if (arg == "--cpu-probes")
                probes = value;
            else if (arg == "--resources")
                resources = value;
            else if (arg == "--input-image")
                input = value;
            else if (arg == "--snapshot")
                snapshot = value;
            else if (arg == "--input-snapshot")
                input_snapshot = value;
            else if (arg == "--reference")
                reference = value;
            else if (arg == "--report")
                report = value;
            else if (arg == "--halation")
                halation = std::stof(value);
            else if (arg == "--mtf")
                mtf = std::stof(value);
            else if (arg == "--lens-blur")
                lens_blur = std::stof(value);
            else if (arg == "--lens-bloom")
                lens_bloom = std::stof(value);
            else if (arg == "--lens-vignette")
                lens_vignette = std::stof(value);
            else {
                std::cerr << "Unknown option " << arg << '\n';
                return 2;
            }
        }
        if (!std::isfinite(exposure) || (!probes.empty() && (grain || stage != 0)))
            return 2;
        if (width < 1 || height < 1 || width > 8192 || height > 8192 || runs < 1 || warmup < 0 || stage < 0
            || stage > 6)
            return 2;
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        if (!device) {
            std::cerr << "Metal unavailable\n";
            return 77;
        }
        id<MTLCommandQueue> queue = [device newCommandQueue];
        const std::size_t count = std::size_t(width) * height;
        std::vector<float> pixels(count * 4, 1.0f);
        if (!input.empty()) {
            OIIO::ImageBuf image(input);
            if (!image.read(0, 0, true, OIIO::TypeDesc::FLOAT) || image.nchannels() < 3)
                return 2;
            const auto& spec = image.spec();
            std::vector<float> raw(std::size_t(spec.width) * spec.height * spec.nchannels);
            if (!image.get_pixels(image.roi(), OIIO::TypeDesc::FLOAT, raw.data()))
                return 2;
            // Input sampling is excluded from all timed sections. The image is
            // interpreted explicitly as AWG3/LogC3 EI800, regardless of file tags.
            for (int y = 0; y < height; ++y)
                for (int x = 0; x < width; ++x) {
                    const int sx = x * spec.width / width, sy = y * spec.height / height;
                    for (int c = 0; c < 3; ++c)
                        pixels[(std::size_t(y) * width + x) * 4 + c]
                            = raw[(std::size_t(sy) * spec.width + sx) * spec.nchannels + c];
                }
        }
        else {
            for (int y = 0; y < height; ++y)
                for (int x = 0; x < width; ++x) {
                    const auto i = (std::size_t(y) * width + x) * 4;
                    pixels[i] = 0.05f + 0.65f * float(x) / std::max(1, width - 1);
                    pixels[i + 1] = 0.05f + 0.65f * float(y) / std::max(1, height - 1);
                    pixels[i + 2] = 0.05f + 0.65f * float((x + 3 * y) % 1024) / 1023.0f;
                }
        }
        const std::size_t bytes = pixels.size() * sizeof(float);
        if (!input_snapshot.empty()) {
            std::ofstream stream(input_snapshot, std::ios::binary);
            stream.write(reinterpret_cast<const char*>(pixels.data()), bytes);
            if (!stream)
                return 2;
        }
        id<MTLBuffer> src = [device newBufferWithBytes:pixels.data() length:bytes options:MTLResourceStorageModeShared];
        id<MTLBuffer> dst = [device newBufferWithLength:bytes options:MTLResourceStorageModeShared];
        FilmvizOfxMetalFrame source, destination;
        source.x2 = destination.x2 = width;
        source.y2 = destination.y2 = height;
        source.row_bytes = destination.row_bytes = width * 4 * sizeof(float);
        source.buffer = (__bridge void*)src;
        destination.buffer = (__bridge void*)dst;
        FilmvizOfxRenderSettings settings;
        settings.negative_profile = negative;
        settings.print_profile = printing;
        settings.exposure_stops = exposure;
        settings.input_profile = 0;
        settings.output_profile = 1;
        settings.grain_enabled = grain;
        settings.negative_grain = grain ? 1.0f : 0.0f;
        settings.print_grain = grain ? 1.0f : 0.0f;
        settings.fast_playback = fast_playback;
        settings.halation_enabled = halation > 0.0f;
        settings.halation_strength = halation;
        settings.negative_mtf_amount = settings.print_mtf_amount = mtf;
        settings.lens.enabled = lens_blur > 0.0f || lens_bloom > 0.0f || lens_vignette > 0.0f;
        settings.lens.edge_softness = lens_blur;
        settings.lens.bloom_strength = lens_bloom;
        settings.lens.vignette_stops = lens_vignette;
        FilmvizDirectMetalProcessor processor;
        processor.set_diagnostic_stage(stage);
        std::string error;
        using Clock = std::chrono::steady_clock;
        std::vector<double> samples;
        double cold = 0;
        std::vector<double> configure_samples, encode_samples, wait_samples;
        for (int i = -warmup; i < runs; ++i) {
            const auto start = Clock::now();
            const bool configured = processor.configure(settings, resources, (__bridge void*)queue, error);
            const auto configured_at = Clock::now();
            if (!configured
                || !processor.render(settings, (__bridge void*)queue, source, destination, 0, 0, width, height, 0.0,
                                     error)) {
                std::cerr << error << '\n';
                return 1;
            }
            const auto encoded_at = Clock::now();
            id<MTLCommandBuffer> fence = [queue commandBuffer];
            [fence commit];
            [fence waitUntilCompleted];
            if (fence.status == MTLCommandBufferStatusError)
                return 1;
            const double ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
            if (i == -warmup)
                cold = ms;
            if (i >= 0) {
                samples.push_back(ms);
                configure_samples.push_back(std::chrono::duration<double, std::milli>(configured_at - start).count());
                encode_samples.push_back(std::chrono::duration<double, std::milli>(encoded_at - configured_at).count());
                wait_samples.push_back(std::chrono::duration<double, std::milli>(Clock::now() - encoded_at).count());
            }
        }
        const float* result = static_cast<const float*>(dst.contents);
        for (std::size_t i = 0; i < pixels.size(); ++i)
            if (!std::isfinite(result[i]))
                return 1;
        for (std::size_t i = 3; i < pixels.size(); i += 4)
            if (result[i] != pixels[i])
                return 1;
        double maximum = 0, squared = 0;
        if (!reference.empty()) {
            std::vector<float> before(pixels.size());
            std::ifstream stream(reference, std::ios::binary);
            if (!stream.read(reinterpret_cast<char*>(before.data()), bytes) || stream.peek() != EOF)
                return 2;
            for (std::size_t i = 0; i < pixels.size(); ++i) {
                if (!std::isfinite(before[i]))
                    return 1;
                const double d = double(result[i]) - before[i];
                maximum = std::max(maximum, std::abs(d));
                squared += d * d;
            }
        }
        if (!snapshot.empty()) {
            std::ofstream stream(snapshot, std::ios::binary);
            stream.write(reinterpret_cast<const char*>(result), bytes);
            if (!stream)
                return 2;
        }
        auto sorted = samples;
        std::sort(sorted.begin(), sorted.end());
        const double median = sorted[sorted.size() / 2];
        nlohmann::json j
            = { { "schema", 1 },
                { "backend", "Metal direct" },
                { "device", device.name.UTF8String },
                { "width", width },
                { "height", height },
                { "runs", runs },
                { "warmup", warmup },
                { "grain", grain },
                { "input_execution", processor.uses_gpu_input() ? "ocio-metal" : "ocio-cpu" },
                { "stage", stage },
                { "input_encoding", "ARRI LogC3 EI800 / AWG3" },
                { "output", "Rec.709 Gamma 2.4" },
                { "exposure_stops", exposure },
                { "negative", settings.negative_profile },
                { "print", settings.print_profile },
                { "cold_ms", cold },
                { "configure_ms", configure_samples },
                { "encode_ms", encode_samples },
                { "completion_ms", wait_samples },
                { "samples_ms", samples },
                { "median_ms", median },
                { "fps", 1000.0 / median },
                { "comparison_max", maximum },
                { "comparison_rms", std::sqrt(squared / pixels.size()) },
                { "scope", "Backend configure + render + GPU completion; excludes input I/O and Resolve overhead" } };
        if (!probes.empty()) {
            std::ifstream stream(probes);
            nlohmann::json coordinates;
            stream >> coordinates;
            FilmPipeline::Settings cfg;
            cfg.resources_directory = resources;
            cfg.negative_profile = negative;
            cfg.print_profile = printing;
            cfg.exposure_stops = exposure;
            FilmPipeline pipeline;
            if (!pipeline.initialize(cfg)) {
                std::cerr << pipeline.error() << '\n';
                return 1;
            }
            InputTransform transform(InputTransform::Encoding(settings.input_profile), resources);
            j["cpu_probes"] = nlohmann::json::array();
            for (const auto& xy : coordinates) {
                int x = xy.at(0), y = xy.at(1);
                if (x < 0 || y < 0 || x >= width || y >= height)
                    return 2;
                auto i = (std::size_t(y) * width + x) * 4;
                std::array<float, 3> input_rgb = { pixels[i], pixels[i + 1], pixels[i + 2] };
                auto ap0 = transform.to_ap0(input_rgb);
                auto cpu = pipeline.process(ap0);
                if (!cpu.valid)
                    return 1;
                j["cpu_probes"].push_back(
                    { { "x", x },
                      { "y", y },
                      { "input", input_rgb },
                      { "ap0", ap0 },
                      { "cpu", cpu.rec709_gamma24 },
                      { "gpu", std::array<float, 3> { result[i], result[i + 1], result[i + 2] } } });
            }
        }
        j["reference_checked"] = !reference.empty();
        j["reference_passed"] = reference.empty() ? nlohmann::json(nullptr) : nlohmann::json(maximum <= 1e-5);
        if (!report.empty()) {
            std::ofstream stream(report);
            stream << j.dump(2) << '\n';
            if (!stream)
                return 2;
        }
        std::cout << j.dump(2) << '\n';
        if (!reference.empty() && maximum > 1e-5) {
            std::cerr << "Strict output-difference gate exceeded: " << maximum << '\n';
            return 1;
        }
    }
}
