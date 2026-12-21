// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "compactfilmprofile.h"
#include "filmpipeline.h"
#include "lut3d.h"
#include "spatialresponsemodel.h"
#include "threading.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <nlohmann/json.hpp>
#include <stdexcept>

using Json = nlohmann::json;
using Clock = std::chrono::steady_clock;
int
main(int argc, char** argv)
{
    try {
        std::string resources = "resources";
        int runs = 7, grid = 17, lut_size = 33, threads = 1;

        for (int i = 1; i < argc; ++i) {
            const std::string option = argv[i];

            if (option == "--help") {
                std::cout << "filmviz_benchmark --resources PATH [--runs 7 --grid 17 --lutsize 33 --threads 1]\n";

                return 0;
            }

            if (i + 1 == argc)
                throw std::runtime_error("missing value for " + option);

            const std::string value = argv[++i];

            if (option == "--resources")
                resources = value;
            else if (option == "--runs")
                runs = std::stoi(value);
            else if (option == "--grid")
                grid = std::stoi(value);
            else if (option == "--lutsize")
                lut_size = std::stoi(value);
            else if (option == "--threads")
                threads = std::stoi(value);
            else
                throw std::runtime_error("unknown option: " + option);
        }

        if (runs < 1 || runs > 101 || grid < 2 || grid > 33 || lut_size < 2 || lut_size > 65 || threads < 1
            || threads > 1024)
            throw std::runtime_error("invalid benchmark size, run count or thread count");

        FilmVizThreading::set_thread_count(threads);

        FilmPipeline::Settings settings;

        settings.resources_directory = resources;

        FilmPipeline pipeline;

        if (!pipeline.initialize(settings))
            throw std::runtime_error(pipeline.error());

        std::vector<std::array<float, 3>> probes;

        for (int b = 0; b < grid; ++b)
            for (int g = 0; g < grid; ++g)
                for (int r = 0; r < grid; ++r)
                    probes.push_back({ float(r) / (grid - 1), float(g) / (grid - 1), float(b) / (grid - 1) });

        std::vector<std::filesystem::path> packages;
        const auto asset_directory = std::filesystem::path(resources) / "profiles/native";
        std::ifstream manifest(asset_directory / "catalog.json");
        const auto catalog = Json::parse(manifest);

        for (const auto& entry : catalog.at("profiles")) {
            const std::string name = entry.at("asset");

            if (std::filesystem::path(name).filename().string() != name)
                throw std::runtime_error("invalid catalog asset name");

            packages.push_back(asset_directory / name);
        }

        std::sort(packages.begin(), packages.end());

        if (packages.empty())
            throw std::runtime_error("no native profiles found");

        Json report = {
            { "protocol", 1 },
            { "backend", "CPU" },
            { "settings",
              { { "grid", grid },
                { "lut_size", lut_size },
                { "threads", threads },
                { "lut_workers", FilmVizThreading::effective_thread_count(lut_size) },
                { "runs", runs },
                { "mtf_size", 256 },
                { "grain_probes", 64 },
                { "negative", settings.negative_profile },
                { "print", settings.print_profile },
                { "profile_count", packages.size() } } },
            { "scope",
              "warm in-process CPU measurements; one unmeasured warm-up per workload; no image I/O, GUI or GPU timings" }
        };

        double checksum = 0;
        const auto measure = [&](const std::string& name, const std::string& scope,
                                 const std::function<double()>& work) {
            checksum += work();  // Warm filesystem and code/data caches; not a cold-load benchmark.

            std::vector<double> times;

            for (int run = 0; run < runs; ++run) {
                const auto start = Clock::now();
                const double value = work();

                times.push_back(std::chrono::duration<double, std::milli>(Clock::now() - start).count());

                if (!std::isfinite(value))
                    throw std::runtime_error("non-finite benchmark result");

                checksum += value;
            }

            auto sorted = times;

            std::sort(sorted.begin(), sorted.end());

            const auto middle = sorted.size() / 2;
            const double median = sorted.size() % 2 ? sorted[middle] : .5 * (sorted[middle - 1] + sorted[middle]);
            const auto p95 = static_cast<std::size_t>(std::ceil(.95 * sorted.size())) - 1;

            report["measurements"][name] = { { "unit", "ms" },
                                             { "median", median },
                                             { "p95", sorted[p95] },
                                             { "minimum", sorted.front() },
                                             { "maximum", sorted.back() },
                                             { "runs", times },
                                             { "scope", scope } };
        };

        measure("profile_decode_all",
                "read and decode all native packages, including allocation/destruction; OS caches warm", [&] {
                    double bytes = 0;
                    for (const auto& file : packages) {
                        CompactFilmProfile profile;
                        if (!profile.load(file.string()))
                            throw std::runtime_error(profile.error());
                        bytes += profile.file_bytes();
                    }
                    return bytes;
                });

        measure("pipeline_lifecycle", "construct, initialize native negative/print pairing and destroy pipeline", [&] {
            FilmPipeline model;
            if (!model.initialize(settings))
                throw std::runtime_error(model.error());
            return 1.0;
        });

        measure("direct_render", "one serial direct spectral evaluation per RGB grid probe", [&] {
            double sum = 0;
            for (const auto& input : probes) {
                const auto output = pipeline.process(input);
                if (!output.valid)
                    throw std::runtime_error("invalid direct output");
                sum += output.ap0[0] + output.ap0[1] + output.ap0[2];
            }
            return sum;
        });

        measure("lut_generate", "allocate and generate spectral RGB LUT using configured workers; no file output", [&] {
            Lut3D lut;
            std::atomic<bool> invalid { false };
            if (!lut.generate(lut_size,
                              [&](const std::array<float, 3>& input, std::array<float, 3>& result) {
                                  const auto output = pipeline.process(input);
                                  if (!output.valid)
                                      invalid = true;
                                  result = output.ap0;
                                  return output.valid;
                              })
                || invalid)
                throw std::runtime_error("invalid LUT benchmark");
            return double(lut.at(lut_size - 1, lut_size - 1, lut_size - 1)[0]);
        });

        measure("grain_response",
                "evaluate 64 downstream grain-response Jacobians, including baseline direct evaluations", [&] {
                    double sum = 0;
                    for (int n = 0; n < 64; ++n) {
                        const float v = float(n) / 63;
                        const auto baseline = pipeline.process({ v, .18f, 1 - v });
                        FilmPipeline::GrainResponse response;
                        if (!pipeline.grain_response(baseline, false, response))
                            throw std::runtime_error("invalid grain response");
                        for (float value : response)
                            sum += value;
                    }
                    return sum;
                });

        SpatialResponseModel spatial;

        if (!pipeline.spatial_response(spatial))
            throw std::runtime_error("native MTF unavailable");

        std::vector<float> image(256 * 256 * 3);

        for (std::size_t n = 0; n < image.size(); ++n)
            image[n] = float(n % 257) / 256;

        SpatialResponseModel::Settings mtf;

        mtf.negative_amount = 1;
        mtf.print_amount = 1;
        measure("mtf_filter", "copy a 256x256 RGB fixture and apply paired native MTF", [&] {
            auto filtered = image;
            if (!spatial.apply(filtered, 256, 256, mtf))
                throw std::runtime_error("MTF filter failed");
            return double(filtered[filtered.size() / 2]);
        });

        report["checksum"] = checksum;

        std::cout << report.dump(2) << '\n';

        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';

        return 1;
    }
}
