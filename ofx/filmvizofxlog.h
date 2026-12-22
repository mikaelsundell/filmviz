// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file filmvizofxlog.h
 * @brief Provides optional OFX event, timing and memory diagnostics.
 */

#include <chrono>
#include <string>

namespace FilmvizOfxLog {

/**
 * @brief Reports whether OFX event logging is enabled.
 */
bool
enabled();

/**
 * @brief Returns the configured OFX diagnostic log path.
 */
std::string
path();

/**
 * @brief Appends a diagnostic event and its optional details when logging is enabled.
 */
void
write(const char* event, const std::string& details = std::string());

/**
 * @brief Reports whether OFX memory diagnostics are enabled.
 */
bool
memory_enabled();

/**
 * @brief Records memory diagnostics for an event when memory logging is enabled.
 */
void
memory(const char* event, const std::string& details = std::string());

/**
 * @class Scope
 * @brief Provides optional OFX event, timing and memory diagnostics.
 */
class Scope {
public:
    /**
     * @brief Starts a timed diagnostic scope for the named event.
     */
    Scope(const char* event, std::string details = std::string());

    /**
     * @brief Finishes an unfinished diagnostic scope when it leaves scope.
     */
    ~Scope();

    /**
     * @brief Disables copying because this object owns noncopyable processing state.
     */
    Scope(const Scope&) = delete;

    /**
     * @brief Disables assignment because this object owns noncopyable processing state.
     */
    Scope& operator=(const Scope&) = delete;

    /**
     * @brief Records completion details and elapsed time once for this scope.
     */
    void finish(const std::string& details = std::string());

private:
    std::string event_;
    std::string details_;
    std::chrono::steady_clock::time_point start_;
    bool finished_ = false;
};

}  // namespace FilmvizOfxLog
