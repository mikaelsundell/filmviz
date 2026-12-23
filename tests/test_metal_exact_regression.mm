// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

// Pins the exact Metal path (FilmvizOfxRenderSettings::fast_playback = false), which is the
// reference signal for the OFX split-cache render. Each workload renders an ARRI LogC3 reference
// frame and checks it against tests/baselines/metal_exact.json: bit-exact (FNV-1a hash of the
// output floats) on the GPU that saved the baseline, and 16 x 9 block means per channel on any
// GPU.
// Normal runs never write the baseline; run with --save only after reviewing an intended change
// to the exact model.

#include "ofx/filmvizdirectmetalprocessor.h"

#import <Metal/Metal.h>

#include <OpenImageIO/imagebuf.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

struct Workload {
    const char* frame;
    const char* negative;
    const char* print;
    float exposure;
    bool grain;
};

constexpr int width = 480, height = 270, blocks_x = 16, blocks_y = 9;

// Block means of a deterministic render. Fast-math GPU arithmetic may differ by about 1e-6 per
// pixel between devices; the split-cache path differs from exact by 1e-4 to 1e-3 per pixel.
constexpr double tolerance = 2e-5;

bool
load_frame(const std::string& path, std::vector<float>& pixels)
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

std::string
fnv1a(const float* data, std::size_t count)
{
    std::uint64_t hash = 1469598103934665603ull;
    const auto* bytes = reinterpret_cast<const unsigned char*>(data);

    for (std::size_t i = 0; i < count * sizeof(float); ++i)
        hash = (hash ^ bytes[i]) * 1099511628201ull;

    char text[17];
    std::snprintf(text, sizeof(text), "%016llx", static_cast<unsigned long long>(hash));
    return text;
}

std::string
workload_key(const Workload& w)
{
    return std::string(w.frame) + "|" + w.negative + "|" + w.print + "|" + std::to_string(w.exposure)
           + (w.grain ? "|grain" : "");
}

}  // namespace

int
main(int argc, char** argv)
{
    const bool save = argc > 1 && std::strcmp(argv[1], "--save") == 0;
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();

    if (!device) {
        std::cout << "Metal unavailable; exact regression test skipped\n";
        return 77;
    }

    const std::string resources = FILMVIZ_TEST_RESOURCE_DIR;
    const std::string baseline_path = FILMVIZ_EXACT_BASELINE;
    const Workload workloads[] = {
        { "ARRI_jonas.dpx", "verita-200d", "kodak-2383", 0.0f, false },
        { "ARRI_jonas.dpx", "verita-200d", "kodak-2383", 2.0f, false },
        { "ARRI_jonas.dpx", "verita-200d", "kodak-2383", -2.0f, false },
        { "ARRI_jonas.dpx", "verita-200d", "kodak-2383", 0.0f, true },
        { "ARRI_jonas.dpx", "vision200t5274", "kodak-2383", 0.0f, false },
        { "ARRI_jonas.dpx", "verita-200d", "kodak-2393", 0.0f, false },
        { "ARRI_jonas.dpx", "verita-200d", "exrprint5386", 0.0f, false },
        { "ARRI_jonas.dpx", "verita-200d", "none", 0.0f, false },
        { "ARRI_jonas.dpx", "ekt100d5285", "none", 0.0f, false },
        { "ARRI_jonas.dpx", "double-x-5222", "kodak-2302", 0.0f, false },
        { "ARRi_horse.dpx", "verita-200d", "kodak-2383", 0.0f, false },
        { "ARRi_horse.dpx", "exr-50d-5245", "kodak-2393", 0.0f, false },
        { "ARRI_mikael.dpx", "verita-200d", "kodak-2383", 0.0f, false },
    };

    nlohmann::json baseline;

    if (!save) {
        std::ifstream stream(baseline_path);

        if (!stream) {
            std::cerr << "missing exact baseline " << baseline_path << " (run with --save after review)\n";
            return 1;
        }
        stream >> baseline;
    }

    id<MTLCommandQueue> queue = [device newCommandQueue];
    FilmvizDirectMetalProcessor processor;
    const std::string device_name = device.name.UTF8String;
    nlohmann::json saved = { { "device", device_name }, { "workloads", nlohmann::json::object() } };
    const bool same_device = !save && baseline.value("device", std::string()) == device_name;
    bool passed = true;

    for (const Workload& w : workloads) {
        std::vector<float> pixels;

        if (!load_frame(resources + "/references/images/" + w.frame, pixels)) {
            std::cerr << "could not read reference frame " << w.frame << '\n';
            return 1;
        }

        const std::size_t bytes = pixels.size() * sizeof(float);
        id<MTLBuffer> source = [device newBufferWithBytes:pixels.data()
                                                   length:bytes
                                                  options:MTLResourceStorageModeShared];
        id<MTLBuffer> destination = [device newBufferWithLength:bytes options:MTLResourceStorageModeShared];
        FilmvizOfxMetalFrame input, output;

        input.x2 = output.x2 = width;
        input.y2 = output.y2 = height;
        input.row_bytes = output.row_bytes = static_cast<std::ptrdiff_t>(width * 4u * sizeof(float));
        input.buffer = (__bridge void*)source;
        output.buffer = (__bridge void*)destination;

        FilmvizOfxRenderSettings settings;

        settings.negative_profile = w.negative;
        settings.print_profile = w.print;
        settings.exposure_stops = w.exposure;
        settings.input_profile = 0;
        settings.output_profile = 1;
        settings.grain_enabled = w.grain;
        settings.negative_grain = settings.print_grain = w.grain ? 1.0f : 0.0f;
        settings.fast_playback = false;

        std::string error;

        if (!processor.configure(settings, resources, (__bridge void*)queue, error)
            || !processor.render(settings, (__bridge void*)queue, input, output, 0, 0, width, height, 0.0, error)) {
            std::cerr << workload_key(w) << ": " << error << '\n';
            return 1;
        }

        id<MTLCommandBuffer> fence = [queue commandBuffer];
        [fence commit];
        [fence waitUntilCompleted];

        const float* data = static_cast<const float*>(destination.contents);
        std::vector<double> means(std::size_t(blocks_x) * blocks_y * 3u, 0.0);
        const int bw = width / blocks_x, bh = height / blocks_y;

        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
                for (int c = 0; c < 3; ++c) {
                    const float value = data[(std::size_t(y) * width + x) * 4u + c];
                    if (!std::isfinite(value)) {
                        std::cerr << workload_key(w) << ": non-finite exact output\n";
                        return 1;
                    }
                    means[(std::size_t(y / bh) * blocks_x + x / bw) * 3u + c] += value;
                }
        for (double& mean : means)
            mean /= double(bw) * bh;

        const std::string key = workload_key(w);
        const std::string hash = fnv1a(data, pixels.size());

        if (save) {
            saved["workloads"][key] = { { "hash", hash }, { "block_means", means } };
            continue;
        }

        const auto& entry = baseline["workloads"].contains(key) ? baseline["workloads"][key] : nlohmann::json();

        if (!entry.is_object() || entry["block_means"].size() != means.size()) {
            std::cerr << key << ": not in baseline (run with --save after review)\n";
            passed = false;
            continue;
        }

        double worst = 0.0;

        for (std::size_t i = 0; i < means.size(); ++i) {
            const double expected = entry["block_means"][i].get<double>();
            worst = std::max(worst, std::abs(means[i] - expected) / std::max(1.0, std::abs(expected)));
        }

        const bool identical = entry["hash"].get<std::string>() == hash;
        const bool ok = worst <= tolerance && (!same_device || identical);

        std::cout << key << ": worst block difference " << worst
                  << (same_device ? (identical ? ", bit-identical" : ", NOT bit-identical") : "")
                  << (ok ? "" : "  FAILED") << '\n';
        passed = passed && ok;
    }

    if (save) {
        std::ofstream stream(baseline_path);

        stream << saved.dump(1) << '\n';
        std::cout << "saved exact baseline " << baseline_path << '\n';
        return stream ? 0 : 1;
    }
    std::cout << "Exact block tolerance " << tolerance
              << (same_device ? "; bit-exact on " + device_name
                              : "; baseline from another GPU, bit-exact check skipped")
              << '\n';
    return passed ? 0 : 1;
}
