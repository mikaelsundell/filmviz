// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "filmpipeline.h"
#include "negative_basis_fixture.h"
#include "negativeprofile.h"
#include "ofx/filmvizdirectopenclprocessor.h"

#define CL_TARGET_OPENCL_VERSION 120
#ifdef __APPLE__
#    include <OpenCL/opencl.h>
#else
#    include <CL/cl.h>
#endif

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

    cl_uint platform_count = 0;

    if (clGetPlatformIDs(0, nullptr, &platform_count) != CL_SUCCESS || platform_count == 0) {
        std::cout << "OpenCL unavailable; direct parity test skipped\n";
        return 77;
    }

    std::vector<cl_platform_id> platforms(platform_count);

    clGetPlatformIDs(platform_count, platforms.data(), nullptr);
    cl_device_id device = nullptr;

    for (cl_platform_id platform : platforms) {
        if (clGetDeviceIDs(platform, CL_DEVICE_TYPE_GPU, 1, &device, nullptr) == CL_SUCCESS)
            break;
    }

    if (!device)
        for (cl_platform_id platform : platforms) {
            if (clGetDeviceIDs(platform, CL_DEVICE_TYPE_DEFAULT, 1, &device, nullptr) == CL_SUCCESS)
                break;
        }

    if (!device) {
        std::cout << "OpenCL device unavailable; direct parity test skipped\n";
        return 77;
    }

    cl_int status = CL_SUCCESS;
    cl_context context = clCreateContext(nullptr, 1, &device, nullptr, nullptr, &status);
    cl_command_queue queue = status == CL_SUCCESS ? clCreateCommandQueue(context, device, 0, &status) : nullptr;

    if (status != CL_SUCCESS || !context || !queue) {
        std::cerr << "could not create OpenCL test context\n";
        return 1;
    }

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

    cl_mem source_buffer = clCreateBuffer(context, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR,
                                          source.size() * sizeof(float), source.data(), &status);
    cl_mem destination_buffer = clCreateBuffer(context, CL_MEM_WRITE_ONLY, destination.size() * sizeof(float), nullptr,
                                               &status);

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

    FilmvizDirectOpenCLProcessor renderer;
    std::string error;
    FilmvizOfxOpenCLFrame input, output;

    input.x2 = output.x2 = static_cast<int>(samples.size());
    input.y2 = output.y2 = 1;
    input.row_bytes = output.row_bytes = static_cast<std::ptrdiff_t>(samples.size() * 4u * sizeof(float));
    input.buffer = source_buffer;
    output.buffer = destination_buffer;

    bool rendered = renderer.configure(settings, options.resources, queue, error)
                    && renderer.render(settings, queue, input, output, 0, 0, input.x2, 1, 0.0, error);

    if (rendered)
        status = clEnqueueReadBuffer(queue, destination_buffer, CL_TRUE, 0, destination.size() * sizeof(float),
                                     destination.data(), 0, nullptr, nullptr);

    if (!rendered || status != CL_SUCCESS) {
        std::cerr << (error.empty() ? "OpenCL readback failed" : error) << '\n';
        return 1;
    }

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
        for (int c = 0; c < 3; ++c)
            maximum_error = std::max(maximum_error, std::abs(destination[i * 4u + c] - expected.ap0[c]));
    }

    const std::vector<float> pointwise = destination;

    settings.halation_enabled = true;
    settings.halation_strength = 0.5f;
    settings.halation_radius = 4.0f;
    settings.halation_threshold = 0.4f;
    settings.negative_mtf_amount = 1.0f;
    settings.print_mtf_amount = 1.0f;
    rendered = renderer.render(settings, queue, input, output, 0, 0, input.x2, 1, 0.0, error);

    if (rendered)
        status = clEnqueueReadBuffer(queue, destination_buffer, CL_TRUE, 0, destination.size() * sizeof(float),
                                     destination.data(), 0, nullptr, nullptr);

    float spatial_change = 0.0f;

    for (std::size_t i = 0; rendered && status == CL_SUCCESS && i < destination.size(); ++i) {
        if (!std::isfinite(destination[i]))
            rendered = false;

        spatial_change = std::max(spatial_change, std::abs(destination[i] - pointwise[i]));
    }

    float native_views_error = 0;

    for (const auto& entry : NegativeProfileCatalog::profiles(options.resources))
        for (const char* printing : { "none", "print", "kodak-2393", "exrprint5386" })
            for (int controls : { 0, 1 }) {
                if (!entry.renderable)
                    continue;
                if (entry.requires_print && std::string(printing) == "none")
                    continue;
                if (entry.reversal && std::string(printing) != "none")
                    continue;
                if (entry.monochrome && std::string(printing) != "none" && std::string(printing) != "print")
                    continue;

                const auto& stock = entry.identifier;

                settings = FilmvizOfxRenderSettings();
                settings.input_profile = 1;
                settings.output_profile = 0;
                settings.negative_profile = stock;
                settings.print_profile = std::string(printing) == "none" ? "none"
                                         : std::string(printing) == "print"
                                             ? (entry.monochrome ? "kodak-2302" : "kodak-2383")
                                             : printing;

                FilmPipeline::Settings expected_settings;
                expected_settings.resources_directory = options.resources;

                expected_settings.negative_profile = stock;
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

                FilmPipeline expected_pipeline;

                if (!expected_pipeline.initialize(expected_settings)
                    || !renderer.configure(settings, options.resources, queue, error)
                    || !renderer.render(settings, queue, input, output, 0, 0, input.x2, 1, 0, error)) {
                    std::cerr << settings.negative_profile << '/' << settings.print_profile << ": " << error
                              << " CPU: " << expected_pipeline.error() << '\n';
                    return 1;
                }

                if (clEnqueueReadBuffer(queue, destination_buffer, CL_TRUE, 0, destination.size() * sizeof(float),
                                        destination.data(), 0, nullptr, nullptr)
                    != CL_SUCCESS)
                    return 1;
                for (std::size_t n = 0; n < samples.size(); ++n) {
                    const auto expected = expected_pipeline.process(samples[n]);
                    if (!expected.valid)
                        return 1;

                    for (int c = 0; c < 3; ++c)
                        native_views_error = std::max(native_views_error,
                                                      std::abs(destination[n * 4u + c] - expected.ap0[c])
                                                          / std::max(1.0f, std::abs(expected.ap0[c])));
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
            || !renderer.configure(settings, fixture.root.string(), queue, error)
            || !renderer.render(settings, queue, input, output, 0, 0, input.x2, 1, 0, error)) {
            std::cerr << settings.negative_profile << ": " << expected.error() << " GPU: " << error << '\n';
            return 1;
        }

        if (clEnqueueReadBuffer(queue, destination_buffer, CL_TRUE, 0, destination.size() * sizeof(float),
                                destination.data(), 0, nullptr, nullptr)
            != CL_SUCCESS)
            return 1;
        for (std::size_t n = 0; n < samples.size(); ++n) {
            auto reference = expected.process(samples[n]);
            if (!reference.valid)
                return 1;

            for (int c = 0; c < 3; ++c)
                native_views_error = std::max(native_views_error, std::abs(reference.ap0[c] - destination[n * 4u + c]));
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
                            || !renderer.configure(settings, fixture.root.string(), queue, error)
                            || !renderer.render(settings, queue, input, output, 0, 0, input.x2, 1, 0, error)) {
                            std::cerr << "Diagnostic " << stock << '/' << printing << ": " << expected.error()
                                      << " GPU: " << error << '\n';
                            return 1;
                        }

                        if (clEnqueueReadBuffer(queue, destination_buffer, CL_TRUE, 0,
                                                destination.size() * sizeof(float), destination.data(), 0, nullptr,
                                                nullptr)
                            != CL_SUCCESS)
                            return 1;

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

                                if (!renderer.render(settings, queue, input, output, 0, 0, input.x2, 1, 0, error))
                                    return 1;
                                if (clEnqueueReadBuffer(queue, destination_buffer, CL_TRUE, 0,
                                                        destination.size() * sizeof(float), destination.data(), 0,
                                                        nullptr, nullptr)
                                    != CL_SUCCESS)
                                    return 1;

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

    std::cout << "Native printed/direct views OpenCL maximum scaled error: " << native_views_error << '\n';
    clReleaseMemObject(destination_buffer);
    clReleaseMemObject(source_buffer);
    clReleaseCommandQueue(queue);
    clReleaseContext(context);

    std::cout << "Direct OpenCL maximum AP0 error: " << maximum_error << '\n';

    return native_views_error <= 0.015f && maximum_error <= 0.015f && rendered && status == CL_SUCCESS
                   && spatial_change > 1e-5f
               ? 0
               : 1;
}
