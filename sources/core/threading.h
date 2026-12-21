// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file threading.h
 * @brief Shares worker-thread limits across LUT generation and image processing.
 */

/**
 * @class FilmVizThreading
 * @brief Process-wide worker-thread configuration shared by LUT generation, image
 * processing, the command-line tool and the Python application.
 */
class FilmVizThreading {
public:
    /**
     * @brief Zero selects the hardware concurrency. Positive values set an explicit
     * worker count.
     */
    static void set_thread_count(int count);

    /**
     * @brief Returns the configured value. Zero means automatic.
     */
    static int thread_count();

    /**
     * @brief Resolves automatic mode and limits workers to the available work.
     */
    static int effective_thread_count(int work_items);
};
