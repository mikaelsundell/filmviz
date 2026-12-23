// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "filmpipeline.h"
#include "negative_basis_fixture.h"
#include "negativeprofile.h"
#include "ofx/filmvizdirectmetalprocessor.h"

#import <Metal/Metal.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

int
main(int argc, char** argv)
{
    const DirectBackendTestOptions options(argc, argv, FILMVIZ_TEST_RESOURCE_DIR);

    if (!options.valid) {
        std::cerr << "Unknown or incomplete backend-test option\n";
        return 1;
    }

    const bool diagnostic_gamuts = options.diagnostic_gamuts;
    const bool diagnostic_dense = options.diagnostic_dense;

    id<MTLDevice> device = MTLCreateSystemDefaultDevice();

    if (!device) {
        std::cout << "Metal unavailable; direct parity test skipped\n";

        return 77;
    }

    id<MTLCommandQueue> queue = [device newCommandQueue];

    std::vector<std::array<float, 3>> samples
        = { { { 0.0f, 0.0f, 0.0f } },    { { 0.18f, 0.18f, 0.18f } }, { { 1.0f, 1.0f, 1.0f } },
            { { 0.18f, 0.02f, 0.01f } }, { { 0.02f, 0.18f, 0.01f } }, { { 0.01f, 0.02f, 0.18f } },
            { { 0.7f, 0.2f, 0.05f } },   { { 0.4f, 0.05f, 0.35f } },  { { 0.02f, 0.4f, 0.35f } },
            { { 2.0f, 0.5f, 0.1f } },    { { 0.1f, 1.5f, 0.3f } },    { { 0.2f, 0.1f, 2.0f } } };

    if (diagnostic_dense) {
        // Include dense chromatic corners and shadow ramps for own-basis parity.
        for (float r : { 0.0f, .02f, .18f, .5f, 1.0f })
            for (float g : { 0.0f, .02f, .18f, .5f, 1.0f })
                for (float b : { 0.0f, .02f, .18f, .5f, 1.0f })
                    samples.push_back({ r, g, b });
        for (int stop = -16; stop <= 8; ++stop) {
            const float y = .18f * std::exp2(float(stop));
            samples.push_back({ y, y, y });
        }
    }

    if (diagnostic_gamuts)
        append_negative_basis_gamut_samples(samples, options.resources);

    std::vector<float> source(samples.size() * 4u, 1.0f), destination(samples.size() * 4u, 0.0f);

    for (std::size_t i = 0; i < samples.size(); ++i)
        for (int c = 0; c < 3; ++c)
            source[i * 4u + c] = samples[i][c];

    id<MTLBuffer> source_buffer = [device newBufferWithBytes:source.data()
                                                      length:source.size() * sizeof(float)
                                                     options:MTLResourceStorageModeShared];
    id<MTLBuffer> destination_buffer = [device newBufferWithLength:destination.size() * sizeof(float)
                                                           options:MTLResourceStorageModeShared];

    FilmvizOfxRenderSettings settings;

    settings.input_profile = 1;
    settings.output_profile = 0;
    settings.exposure_stops = 0.35f;
    settings.negative_flash_percent = 1.2f;
    settings.print_flash_percent = 0.8f;
    settings.push_pull_stops = 0.4f;
    settings.color_density = 0.7f;
    settings.color_depth = 1.3f;
    settings.negative_bleach_bypass = 0.15f;
    settings.print_bleach_bypass = 0.1f;
    settings.printer_light_red = 26.0f;
    settings.printer_light_green = 24.5f;
    settings.printer_light_blue = 25.5f;
    settings.printer_temperature = 3350.0f;

    FilmvizDirectMetalProcessor renderer;
    std::string error;

    if (!renderer.configure(settings, options.resources, (__bridge void*)queue, error)) {
        std::cerr << settings.negative_profile << '/' << settings.print_profile << ": " << error << '\n';
        return 1;
    }

    FilmvizOfxMetalFrame input, output;

    input.x2 = output.x2 = static_cast<int>(samples.size());
    input.y2 = output.y2 = 1;
    input.row_bytes = output.row_bytes = static_cast<std::ptrdiff_t>(samples.size() * 4u * sizeof(float));
    input.buffer = (__bridge void*)source_buffer;
    output.buffer = (__bridge void*)destination_buffer;

    if (!renderer.render(settings, (__bridge void*)queue, input, output, 0, 0, input.x2, 1, 0.0, error)) {
        std::cerr << settings.negative_profile << '/' << settings.print_profile << ": " << error << '\n';
        return 1;
    }

    id<MTLCommandBuffer> fence = [queue commandBuffer];
    [fence commit];
    [fence waitUntilCompleted];
    std::copy_n(static_cast<const float*>(destination_buffer.contents), destination.size(), destination.data());

    FilmPipeline::Settings cpu_settings;

    cpu_settings.resources_directory = options.resources;
    cpu_settings.exposure_stops = settings.exposure_stops;
    cpu_settings.negative_flash_percent = settings.negative_flash_percent;
    cpu_settings.print_flash_percent = settings.print_flash_percent;
    cpu_settings.push_pull_stops = settings.push_pull_stops;
    cpu_settings.color_density = settings.color_density;
    cpu_settings.color_depth = settings.color_depth;
    cpu_settings.negative_bleach_bypass = settings.negative_bleach_bypass;
    cpu_settings.print_bleach_bypass = settings.print_bleach_bypass;
    cpu_settings.printer_light_red = settings.printer_light_red;
    cpu_settings.printer_light_green = settings.printer_light_green;
    cpu_settings.printer_light_blue = settings.printer_light_blue;
    cpu_settings.printer_temperature_kelvin = settings.printer_temperature;

    FilmPipeline reference;

    if (!reference.initialize(cpu_settings)) {
        std::cerr << reference.error() << '\n';
        return 1;
    }

    float maximum_error = 0.0f;

    for (std::size_t i = 0; i < samples.size(); ++i) {
        const auto expected = reference.process(samples[i]);

        if (!expected.valid)
            return 1;

        float sample_error = 0.0f;

        for (int c = 0; c < 3; ++c) {
            const float difference = std::abs(destination[i * 4u + c] - expected.ap0[c]);

            sample_error = std::max(sample_error, difference);
            maximum_error = std::max(maximum_error, difference);
        }

        if (sample_error > 0.01f) {
            std::cout << i << " input=" << samples[i][0] << ',' << samples[i][1] << ',' << samples[i][2]
                      << " cpu=" << expected.ap0[0] << ',' << expected.ap0[1] << ',' << expected.ap0[2]
                      << " metal=" << destination[i * 4u] << ',' << destination[i * 4u + 1] << ','
                      << destination[i * 4u + 2] << " error=" << sample_error << '\n';
        }
    }

    const std::vector<float> pointwise = destination;

    settings.halation_enabled = true;
    settings.halation_strength = 0.5f;
    settings.halation_radius = 4.0f;
    settings.halation_threshold = 0.4f;
    settings.negative_mtf_amount = 1.0f;
    settings.print_mtf_amount = 1.0f;

    if (!renderer.render(settings, (__bridge void*)queue, input, output, 0, 0, input.x2, 1, 0.0, error)) {
        std::cerr << settings.negative_profile << '/' << settings.print_profile << ": " << error << '\n';
        return 1;
    }

    fence = [queue commandBuffer];
    [fence commit];
    [fence waitUntilCompleted];
    std::copy_n(static_cast<const float*>(destination_buffer.contents), destination.size(), destination.data());

    float spatial_change = 0.0f;

    for (std::size_t i = 0; i < destination.size(); ++i) {
        if (!std::isfinite(destination[i]))
            return 1;

        spatial_change = std::max(spatial_change, std::abs(destination[i] - pointwise[i]));
    }

    settings.negative_profile = "exr-50d-5245";
    settings.halation_enabled = false;
    settings.negative_mtf_amount = 0.0f;
    settings.print_mtf_amount = 0.0f;
    settings.exposure_stops = 0.0f;
    settings.negative_flash_percent = 0.0f;
    settings.print_flash_percent = 0.0f;
    settings.push_pull_stops = 0.0f;
    settings.color_density = 0.0f;
    settings.color_depth = FilmColorResponse::standard_color_depth;
    settings.negative_bleach_bypass = 0.0f;
    settings.print_bleach_bypass = 0.0f;
    settings.printer_light_red = 25.0f;
    settings.printer_light_green = 25.0f;
    settings.printer_light_blue = 25.0f;

    if (!renderer.configure(settings, options.resources, (__bridge void*)queue, error)
        || !renderer.render(settings, (__bridge void*)queue, input, output, 0, 0, input.x2, 1, 0.0, error)) {
        std::cerr << settings.negative_profile << '/' << settings.print_profile << ": " << error << '\n';
        return 1;
    }

    fence = [queue commandBuffer];
    [fence commit];
    [fence waitUntilCompleted];
    std::copy_n(static_cast<const float*>(destination_buffer.contents), destination.size(), destination.data());
    cpu_settings = FilmPipeline::Settings();
    cpu_settings.resources_directory = options.resources;
    cpu_settings.negative_profile = settings.negative_profile;

    FilmPipeline exr_reference;

    if (!exr_reference.initialize(cpu_settings)) {
        std::cerr << exr_reference.error() << '\n';
        return 1;
    }

    float exr_maximum_error = 0.0f;

    for (std::size_t i = 0; i < samples.size(); ++i) {
        const auto expected = exr_reference.process(samples[i]);

        if (!expected.valid)
            return 1;

        float sample_error = 0.0f;

        for (int c = 0; c < 3; ++c)
            sample_error = std::max(sample_error, std::abs(destination[i * 4u + c] - expected.ap0[c]));
        exr_maximum_error = std::max(exr_maximum_error, sample_error);

        if (sample_error > 0.01f)
            std::cout << "EXR sample " << i << " input=" << samples[i][0] << ',' << samples[i][1] << ','
                      << samples[i][2] << " cpu=" << expected.ap0[0] << ',' << expected.ap0[1] << ',' << expected.ap0[2]
                      << " metal=" << destination[i * 4u] << ',' << destination[i * 4u + 1] << ','
                      << destination[i * 4u + 2] << " error=" << sample_error << '\n';
    }

    std::cout << "Direct Metal maximum AP0 error: " << maximum_error << '\n';
    std::cout << "EXR 50D Metal maximum AP0 error: " << exr_maximum_error << '\n';
    float mono_maximum_error = 0.0f;

    for (const char* stock : { "double-x-5222", "double-x-5222-d96-9m" })
        for (const char* printing : { "none", "kodak-2302", "kodak-2302-d97-2m", "kodak-2302-d97-3_5m",
                                      "kodak-2302-d97-7m", "kodak-2302-d97-9m" }) {
            settings.negative_profile = stock;
            settings.print_profile = printing;

            if (!renderer.configure(settings, options.resources, (__bridge void*)queue, error)
                || !renderer.render(settings, (__bridge void*)queue, input, output, 0, 0, input.x2, 1, 0.0, error)) {
                std::cerr << settings.negative_profile << '/' << settings.print_profile << ": " << error << '\n';
                return 1;
            }

            fence = [queue commandBuffer];
            [fence commit];
            [fence waitUntilCompleted];
            std::copy_n(static_cast<const float*>(destination_buffer.contents), destination.size(), destination.data());
            cpu_settings.negative_profile = stock;
            cpu_settings.print_profile = printing;

            FilmPipeline mono_reference;

            if (!mono_reference.initialize(cpu_settings)) {
                std::cerr << mono_reference.error() << '\n';
                return 1;
            }

            for (std::size_t i = 0; i < samples.size(); ++i) {
                const auto expected = mono_reference.process(samples[i]);

                if (!expected.valid)
                    return 1;
                for (int c = 0; c < 3; ++c)
                    mono_maximum_error = std::max(mono_maximum_error,
                                                  std::abs(destination[i * 4u + c] - expected.ap0[c]));
            }
        }

    float negative_view_error = 0;

    for (const char* stock : { "verita-200d", "kodak-50d", "exr-50d-5245" }) {
        settings.negative_profile = stock;
        settings.print_profile = "none";
        cpu_settings.negative_profile = stock;
        cpu_settings.print_profile = "none";

        FilmPipeline negative_reference;

        if (!negative_reference.initialize(cpu_settings)
            || !renderer.configure(settings, options.resources, (__bridge void*)queue, error)
            || !renderer.render(settings, (__bridge void*)queue, input, output, 0, 0, input.x2, 1, 0.0, error)) {
            std::cerr << settings.negative_profile << '/' << settings.print_profile << ": " << error << '\n';
            return 1;
        }

        fence = [queue commandBuffer];
        [fence commit];
        [fence waitUntilCompleted];
        std::copy_n(static_cast<const float*>(destination_buffer.contents), destination.size(), destination.data());

        for (std::size_t n = 0; n < samples.size(); ++n) {
            const auto expected = negative_reference.process(samples[n]);
            if (!expected.valid)
                return 1;

            for (int c = 0; c < 3; ++c)
                negative_view_error = std::max(negative_view_error, std::abs(destination[n * 4u + c] - expected.ap0[c])
                                                                        / std::max(1.0f, std::abs(expected.ap0[c])));
        }
    }

    float port_error = 0;

    for (const auto& stock : NegativeProfileCatalog::profiles(options.resources))
        for (const char* printing : { "none", "kodak-2383", "kodak-2393", "exrprint5386" })
            for (int controls : { 0, 1 }) {
                if (!stock.renderable || stock.monochrome)
                    continue;
                if (stock.requires_print && std::string(printing) == "none")
                    continue;
                if (stock.reversal && std::string(printing) != "none")
                    continue;

                settings = FilmvizOfxRenderSettings();
                settings.input_profile = 1;
                settings.output_profile = 0;
                settings.negative_profile = stock.identifier;
                settings.print_profile = printing;

                FilmPipeline::Settings expected_settings;
                expected_settings.resources_directory = options.resources;

                expected_settings.negative_profile = stock.identifier;
                expected_settings.print_profile = settings.print_profile;

                const bool native_print = settings.print_profile == "kodak-2393"
                                          || settings.print_profile == "exrprint5386";

                if (controls && !native_print)
                    continue;
                if (controls && native_print) {
                    settings.print_flash_percent = expected_settings.print_flash_percent = .8f;
                    settings.print_bleach_bypass = expected_settings.print_bleach_bypass = .15f;
                    settings.printer_light_red = expected_settings.printer_light_red = 26.0f;
                    settings.printer_light_blue = expected_settings.printer_light_blue = 24.5f;
                }

                FilmPipeline expected;

                if (!expected.initialize(expected_settings)
                    || !renderer.configure(settings, options.resources, (__bridge void*)queue, error)
                    || !renderer.render(settings, (__bridge void*)queue, input, output, 0, 0, input.x2, 1, 0, error)) {
                    std::cerr << settings.negative_profile << '/' << settings.print_profile << ": " << error << '\n';
                    return 1;
                }

                fence = [queue commandBuffer];
                [fence commit];
                [fence waitUntilCompleted];
                std::copy_n(static_cast<const float*>(destination_buffer.contents), destination.size(),
                            destination.data());

                for (std::size_t n = 0; n < samples.size(); ++n) {
                    auto reference = expected.process(samples[n]);
                    if (!reference.valid)
                        return 1;

                    for (int c = 0; c < 3; ++c)
                        port_error = std::max(port_error, std::abs(reference.ap0[c] - destination[n * 4u + c])
                                                              / std::max(1.0f, std::abs(reference.ap0[c])));
                }
            }

    {
        ProfilePortFixture fixture(options.resources);

        settings = FilmvizOfxRenderSettings();
        settings.input_profile = 1;
        settings.output_profile = 0;
        settings.negative_profile = "fixture-reversal";
        settings.print_profile = "none";

        FilmPipeline::Settings expected_settings;
        expected_settings.resources_directory = fixture.root.string();

        expected_settings.negative_profile = settings.negative_profile;
        expected_settings.print_profile = "none";

        FilmPipeline expected;

        if (!expected.initialize(expected_settings)
            || !renderer.configure(settings, fixture.root.string(), (__bridge void*)queue, error)
            || !renderer.render(settings, (__bridge void*)queue, input, output, 0, 0, input.x2, 1, 0, error)) {
            std::cerr << settings.negative_profile << '/' << settings.print_profile << ": " << error << '\n';
            return 1;
        }

        fence = [queue commandBuffer];
        [fence commit];
        [fence waitUntilCompleted];
        std::copy_n(static_cast<const float*>(destination_buffer.contents), destination.size(), destination.data());

        for (std::size_t n = 0; n < samples.size(); ++n) {
            auto reference = expected.process(samples[n]);
            if (!reference.valid)
                return 1;

            for (int c = 0; c < 3; ++c)
                port_error = std::max(port_error, std::abs(reference.ap0[c] - destination[n * 4u + c]));
        }
    }

    float diagnostic_error = 0;

    {
        NegativeBasisFixture fixture(options.resources, diagnostic_gamuts);

        for (const auto* stock : negative_basis_stocks(diagnostic_gamuts))
            for (const auto* printing : negative_basis_prints(diagnostic_gamuts))
                for (float trim : negative_basis_trims(diagnostic_gamuts))
                    for (int controls : { 0, 1 }) {
                        settings = FilmvizOfxRenderSettings();
                        settings.input_profile = 1;
                        settings.output_profile = 0;
                        settings.negative_profile = stock;
                        settings.print_profile = printing;
                        settings.color_density = trim;

                        FilmPipeline::Settings expected_settings;
                        expected_settings.resources_directory = fixture.root.string();

                        expected_settings.negative_profile = stock;
                        expected_settings.print_profile = printing;
                        expected_settings.color_density = trim;

                        if (controls) {
                            settings.negative_flash_percent = expected_settings.negative_flash_percent = 1.2f;
                            settings.print_flash_percent = expected_settings.print_flash_percent = .8f;
                            settings.negative_bleach_bypass = expected_settings.negative_bleach_bypass = .15f;
                            settings.print_bleach_bypass = expected_settings.print_bleach_bypass = .1f;
                            settings.push_pull_stops = expected_settings.push_pull_stops = .4f;
                        }

                        FilmPipeline expected;

                        if (!expected.initialize(expected_settings)
                            || !renderer.configure(settings, fixture.root.string(), (__bridge void*)queue, error)
                            || !renderer.render(settings, (__bridge void*)queue, input, output, 0, 0, input.x2, 1, 0,
                                                error)) {
                            std::cerr << "Diagnostic " << stock << '/' << printing << ": " << expected.error()
                                      << " GPU: " << error << '\n';
                            return 1;
                        }

                        fence = [queue commandBuffer];
                        [fence commit];
                        [fence waitUntilCompleted];
                        std::copy_n(static_cast<const float*>(destination_buffer.contents), destination.size(),
                                    destination.data());

                        float case_error = 0;

                        for (std::size_t n = 0; n < samples.size(); ++n) {
                            const auto reference = expected.process(samples[n]);
                            if (!reference.valid)
                                return 1;

                            for (int c = 0; c < 3; ++c) {
                                const float actual = destination[n * 4u + c];
                                if (!std::isfinite(actual))
                                    return 1;

                                case_error = std::max(case_error, std::abs(reference.ap0[c] - actual)
                                                                      / std::max(1.0f, std::abs(reference.ap0[c])));
                            }
                        }

                        std::cout << "Diagnostic " << stock << '/' << printing << " trim=" << trim
                                  << " controls=" << controls << " scaled error=" << case_error << '\n';
                        diagnostic_error = std::max(diagnostic_error, case_error);

                        if (diagnostic_dense && trim == -4 && !controls && std::string(printing) == "none")
                            for (unsigned stage = 1; stage <= 5; ++stage) {
                                renderer.set_diagnostic_stage(stage);

                                if (!renderer.render(settings, (__bridge void*)queue, input, output, 0, 0, input.x2, 1,
                                                     0, error))
                                    return 1;

                                fence = [queue commandBuffer];
                                [fence commit];
                                [fence waitUntilCompleted];
                                std::copy_n(static_cast<const float*>(destination_buffer.contents), destination.size(),
                                            destination.data());

                                float worst = 0;
                                std::size_t worst_n = 0;
                                int worst_c = 0;
                                float expected_value = 0, actual_value = 0;

                                for (std::size_t n = 0; n < samples.size(); ++n) {
                                    const auto reference = expected.process(samples[n]);
                                    const auto d = stage == 1   ? FilmDensity { reference.negative_exposure.red,
                                                                              reference.negative_exposure.green,
                                                                              reference.negative_exposure.blue }
                                                   : stage == 2 ? reference.negative_status_m_density
                                                                : reference.calibrated_negative_density;

                                    auto coefficients
                                        = negative_basis_reconstruction_coefficients(samples[n], fixture.root.string(),
                                                                                     stage == 5);
                                    const float values[] = { stage >= 4 ? coefficients[0] : d.red,
                                                             stage >= 4 ? coefficients[1] : d.green,
                                                             stage >= 4 ? coefficients[2] : d.blue };

                                    for (int c = 0; c < 3; ++c) {
                                        const float difference = std::abs(values[c] - destination[n * 4u + c])
                                                                 / std::max(1.0f, std::abs(values[c]));

                                        if (difference > worst) {
                                            worst = difference;
                                            worst_n = n;
                                            worst_c = c;
                                            expected_value = values[c];
                                            actual_value = destination[n * 4u + c];
                                        }
                                    }
                                }

                                std::cout << "Boundary " << stock << " stage=" << stage << " error=" << worst
                                          << " input=" << samples[worst_n][0] << ',' << samples[worst_n][1] << ','
                                          << samples[worst_n][2] << " channel=" << worst_c << " CPU=" << expected_value
                                          << " GPU=" << actual_value << '\n';

                                renderer.set_diagnostic_stage(0);
                            }
                    }
    }

    std::cout << "Diagnostic sample count=" << samples.size() << " maximum scaled error=" << diagnostic_error
              << " criterion=0.015\n";

    if (diagnostic_error > 0.015f) {
        std::cerr << "Diagnostic backend parity FAILED; do not promote the own-dye model\n";
        return 1;
    }

    std::cout << "All enabled negatives + reversal fixture Metal maximum scaled error: " << port_error << '\n';
    std::cout << "Color negative view Metal maximum scaled AP0 error: " << negative_view_error << '\n';

    std::cout << "Double-X Metal maximum AP0 error: " << mono_maximum_error << '\n';

    return port_error <= 0.015f && maximum_error <= 0.015f && exr_maximum_error <= 0.015f
                   && negative_view_error <= 0.015f && mono_maximum_error <= 0.015f && spatial_change > 1e-5f
               ? 0
               : 1;
}
