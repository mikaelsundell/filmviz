// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file filmvizdirectopenclprocessor.h
 * @brief Adapts direct film processing to host-provided OpenCL frames and queues.
 */

#include "filmvizofxprocessor.h"

#include <cstddef>
#include <memory>
#include <string>

/**
 * @brief Host-owned OpenCL image buffer, pixel bounds and row stride in bytes.
 */
struct FilmVizOfxOpenCLFrame {
    int x1 = 0;
    int y1 = 0;
    int x2 = 0;
    int y2 = 0;
    std::ptrdiff_t row_bytes = 0;
    void* buffer = nullptr;
};

/**
 * @class FilmVizDirectOpenCLProcessor
 * @brief Adapts direct film processing to host-provided OpenCL frames and queues.
 */
class FilmVizDirectOpenCLProcessor {
public:
    /**
     * @brief Creates a FilmVizDirectOpenCLProcessor instance.
     */
    FilmVizDirectOpenCLProcessor();

    /**
     * @brief Releases resources owned by the FilmVizDirectOpenCLProcessor instance.
     */
    ~FilmVizDirectOpenCLProcessor();

    /**
     * @brief Disables copying because this object owns noncopyable processing state.
     */
    FilmVizDirectOpenCLProcessor(const FilmVizDirectOpenCLProcessor&) = delete;

    /**
     * @brief Disables assignment because this object owns noncopyable processing state.
     */
    FilmVizDirectOpenCLProcessor& operator=(const FilmVizDirectOpenCLProcessor&) = delete;

    /**
     * @brief Same stage boundary probes as the Metal backend; never exposed in OFX UI.
     */
    void set_diagnostic_stage(unsigned stage);

    /**
     * @brief Prepares profile data and OpenCL resources for the host command queue.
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
    bool render(const FilmVizOfxRenderSettings& settings, void* command_queue, const FilmVizOfxOpenCLFrame& source,
                const FilmVizOfxOpenCLFrame& destination, int render_x1, int render_y1, int render_x2, int render_y2,
                double time, std::string& error);

    /**
     * @brief Transfers the requested frame region through CPU processing using the host GPU queue.
     *
     * The supplied abort callback supports cancellation. Failures are reported through error.
     */
    bool render_cpu_bridge(FilmVizOfxProcessor& cpu_processor, void* command_queue, const FilmVizOfxOpenCLFrame& source,
                           const FilmVizOfxOpenCLFrame& destination, int render_x1, int render_y1, int render_x2,
                           int render_y2, double time, const FilmVizOfxProcessor::Abort& abort, std::string& error);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
