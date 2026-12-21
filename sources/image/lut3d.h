// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file lut3d.h
 * @brief Stores, evaluates and writes RGB transforms in the .cube lattice convention.
 */

#include <array>
#include <functional>
#include <string>
#include <vector>

/**
 * @class Lut3D
 * @brief Simple RGB 3D LUT container used by FilmViz. The storage/order matches the
 * .cube convention: red changes fastest, then green, then blue.
 */
class Lut3D {
public:
    /**
     * @brief Three floating-point RGB components in the evaluator's declared encoding.
     */
    using RGB = std::array<float, 3>;

    /**
     * @brief Pixel transform callback; writes the output RGB and returns false on failure.
     */
    using Evaluator = std::function<bool(const RGB&, RGB&)>;

    /**
     * @brief Progress callback receiving completed and total blue-axis lattice slices.
     */
    using Progress = std::function<void(int completed_slices, int total_slices)>;

    /**
     * @brief Mean/maximum interpolation errors, evaluated sample count and validation status.
     */
    struct Validation {
        double mean_abs_error = 0.0;
        double max_abs_error = 0.0;
        int samples = 0;
        bool valid = false;
    };

    /**
     * @brief Evaluates an RGB lattice over [0, 1] with optional slice-progress reporting.
     */
    bool generate(int size, const Evaluator& evaluator, const Progress& progress = Progress());

    /**
     * @brief Assign already-evaluated LUT values in FilmViz/.cube storage order
     * (red fastest, then green, then blue). Used by persistent/prebaked caches
     * to avoid re-running the generation/threading path while loading.
     */
    bool assign(int size, const std::vector<RGB>& values);

    /**
     * @brief Reports whether LUT storage matches the configured lattice edge length.
     */
    bool valid() const;

    /**
     * @brief Returns the number of lattice samples along each RGB axis.
     */
    int size() const;

    /**
     * @brief Returns a lattice node by red, green and blue indices; callers supply valid indices.
     */
    const RGB& at(int red, int green, int blue) const;

    /**
     * @brief Evaluates the LUT using trilinear interpolation.
     */
    RGB sample_trilinear(const RGB& input) const;

    /**
     * @brief Evaluates the LUT using tetrahedral interpolation.
     */
    RGB sample_tetrahedral(const RGB& input) const;

    /**
     * @brief Writes the LUT in .cube order with the supplied title and comment lines.
     */
    bool write_cube(const std::string& filename, const std::string& title,
                    const std::vector<std::string>& comments = {}) const;

    /**
     * @brief Compares interpolated LUT values with the evaluator on a regular validation grid.
     */
    Validation validate(const Evaluator& evaluator, int grid_size = 5) const;

private:
    RGB& at_mutable(int red, int green, int blue);

    int size_ = 0;
    std::vector<RGB> values_;
};
