// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file filmvizopenurl.h
 * @brief Opens Filmviz information links through the platform browser service.
 */

/**
 * @brief Open a fixed Filmviz information URL in the user's default browser.
 */
bool
filmviz_open_url(const char* url);
