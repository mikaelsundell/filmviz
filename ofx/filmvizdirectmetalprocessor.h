// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file filmvizdirectmetalprocessor.h
 * @brief Adapts direct film processing to host-provided Metal frames and queues.
 */

#include "filmvizofxprocessor.h"

#include <cstddef>
#include <memory>
#include <string>

/**
 * @brief Host-owned Metal image buffer, pixel bounds and row stride in bytes.
 */
struct FilmVizOfxMetalFrame {
    int x1 = 0;
    int y1 = 0;
    int x2 = 0;
    int y2 = 0;
    std::ptrdiff_t row_bytes = 0;
    void* buffer = nullptr;
};

/**
 * @class FilmVizDirectMetalProcessor
 * @brief Direct spectral Metal backend. This renderer does not sample a transform
 * LUT: measured tables are uploaded once and the film pipeline is evaluated
 * for each pixel with live controls.
 */
class FilmVizDirectMetalProcessor {
public:
    /**
     * @brief Creates a FilmVizDirectMetalProcessor instance.
     */
    FilmVizDirectMetalProcessor();

    /**
     * @brief Releases resources owned by the FilmVizDirectMetalProcessor instance.
     */
    ~FilmVizDirectMetalProcessor();

    /**
     * @brief Disables copying because this object owns noncopyable processing state.
     */
    FilmVizDirectMetalProcessor(const FilmVizDirectMetalProcessor&) = delete;

    /**
     * @brief Disables assignment because this object owns noncopyable processing state.
     */
    FilmVizDirectMetalProcessor& operator=(const FilmVizDirectMetalProcessor&) = delete;

    /**
     * @brief Drops cached profile-dependent state so the next configuration rebuilds it.
     */
    void invalidate_profiles();

    /**
     * @brief Diagnostic only: 0=normal, 1=exposure, 2=Status-M, 3=coordinates,
     * 4=rgb2spec lookup coefficients, 5=refined coefficients, 6=OCIO input AP0.
     * AP0 output only.
     */
    void set_diagnostic_stage(unsigned stage);

    /**
     * @brief Includes allocations from all users of the host-provided Metal device.
     */
    static std::size_t device_allocated_bytes(void* command_queue);

    /** @brief Reports whether the last render evaluated its OCIO input transform on Metal. */
    bool uses_gpu_input() const;

    /**
     * @brief Prepares profile data and Metal resources for the host command queue.
     *
     * @return False with an explanatory error if backend configuration fails.
     */
    bool configure(const FilmVizOfxRenderSettings& settings, const std::string& resources_directory,
                   void* command_queue, std::string& error);

    /**
     * @brief Evaluates the direct spectral pipeline within the requested destination rectangle.
     *
     * @return False with an explanatory error if GPU rendering fails.
     */
    bool render(const FilmVizOfxRenderSettings& settings, void* command_queue, const FilmVizOfxMetalFrame& source,
                const FilmVizOfxMetalFrame& destination, int render_x1, int render_y1, int render_x2, int render_y2,
                double time, std::string& error);

    /**
     * @brief Transfers the requested frame region through CPU processing using the host GPU queue.
     *
     * The supplied abort callback supports cancellation. Failures are reported through error.
     */
    bool render_cpu_bridge(FilmVizOfxProcessor& cpu_processor, void* command_queue, const FilmVizOfxMetalFrame& source,
                           const FilmVizOfxMetalFrame& destination, int render_x1, int render_y1, int render_x2,
                           int render_y2, double time, const FilmVizOfxProcessor::Abort& abort, std::string& error);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
