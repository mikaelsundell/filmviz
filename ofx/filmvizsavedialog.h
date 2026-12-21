// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file filmvizsavedialog.h
 * @brief Requests an output LUT filename through the native save dialog.
 */
#include <string>
/**
 * @brief Empty path with empty error means the user cancelled.
 */
std::string
filmviz_save_lut_dialog(std::string& error);
