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
struct FilmvizOfxOpenCLFrame {
    int x1 = 0;
    int y1 = 0;
    int x2 = 0;
    int y2 = 0;
    std::ptrdiff_t row_bytes = 0;
    void* buffer = nullptr;
};

/**
 * @class FilmvizDirectOpenCLProcessor
 * @brief Adapts direct film processing to host-provided OpenCL frames and queues.
 */
class FilmvizDirectOpenCLProcessor {
public:
    /**
     * @brief Creates a FilmvizDirectOpenCLProcessor instance.
     */
    FilmvizDirectOpenCLProcessor();

    /**
     * @brief Releases resources owned by the FilmvizDirectOpenCLProcessor instance.
     */
    ~FilmvizDirectOpenCLProcessor();

    /**
     * @brief Disables copying because this object owns noncopyable processing state.
     */
    FilmvizDirectOpenCLProcessor(const FilmvizDirectOpenCLProcessor&) = delete;

    /**
     * @brief Disables assignment because this object owns noncopyable processing state.
     */
    FilmvizDirectOpenCLProcessor& operator=(const FilmvizDirectOpenCLProcessor&) = delete;

    /**
     * @brief Same stage boundary probes as the Metal backend; never exposed in OFX UI.
     */
    void set_diagnostic_stage(unsigned stage);

    /**
     * @brief Prepares profile data and OpenCL resources for the host command queue.
     *
     * @return False with an explanatory error if backend configuration fails.
     */
    bool configure(const FilmvizOfxRenderSettings& settings, const std::string& resources_directory,
                   void* command_queue, std::string& error);

    /**
     * @brief Evaluates the direct spectral pipeline within the requested destination rectangle.
     *
     * @return False with an explanatory error if GPU rendering fails.
     */
    bool render(const FilmvizOfxRenderSettings& settings, void* command_queue, const FilmvizOfxOpenCLFrame& source,
                const FilmvizOfxOpenCLFrame& destination, int render_x1, int render_y1, int render_x2, int render_y2,
                double time, std::string& error);

    /**
     * @brief Transfers the requested frame region through CPU processing using the host GPU queue.
     *
     * The supplied abort callback supports cancellation. Failures are reported through error.
     */
    bool render_cpu_bridge(FilmvizOfxProcessor& cpu_processor, void* command_queue, const FilmvizOfxOpenCLFrame& source,
                           const FilmvizOfxOpenCLFrame& destination, int render_x1, int render_y1, int render_x2,
                           int render_y2, double time, const FilmvizOfxProcessor::Abort& abort, std::string& error);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
