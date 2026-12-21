// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file ocioconfig.h
 * @brief Loads and caches the OCIO configuration and its colour-space catalogue.
 */
#include <OpenColorIO/OpenColorIO.h>
#include <string>
#include <vector>

namespace FilmVizOCIO {

/**
 * @brief Shared OCIO configuration and its ordered colour-space names.
 */
struct Catalog {
    OCIO_NAMESPACE::ConstConfigRcPtr config;
    std::vector<std::string> names;
};

/**
 * @brief Returns the cached OCIO configuration catalogue for the resource directory.
 */
const Catalog&
catalog(const std::string& resources);
}  // namespace FilmVizOCIO
