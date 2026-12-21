// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file compactfilmprofile.h
 * @brief Reads FVPROF packages and samples native measurement curves.
 */

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

/**
 * @class CompactFilmProfile
 * @brief Imported stock measurements, not an initialized negative/print pipeline.
 * Native packages are the sole stock-data source; reference tables are separate.
 */
class CompactFilmProfile {
public:
    /**
     * @brief Resampled coordinates, values and a mask distinguishing measured support from missing data.
     */
    struct Grid {
        std::vector<double> positions;
        std::vector<float> values;
        std::vector<std::uint8_t> measured_support;
    };

    /**
     * @brief Native curve samples and their quantity, unit, reference and interpolation metadata.
     */
    struct Series {
        std::string group_id, kind, variant_id, id, record, role, origin;
        std::string x_quantity, x_unit, x_scale;
        std::string y_quantity, y_unit, y_scale, measurement_system, reference;
        std::string interpolation, domain_basis;
        std::vector<double> x;
        std::vector<float> y;

        /**
         * @brief Interpolate stored quantities; no logarithm, unit conversion or tails.
         */
        bool sample(double position, float& value) const;

        /**
         * @brief Outside measured support: mask=0 and value=NaN, never silent zero-fill.
         */
        bool resample(double minimum, double maximum, double step, Grid& grid) const;
    };

    /**
     * @brief Validates and loads a versioned FVPROF package, retaining an error on failure.
     */
    bool load(const std::string& filename);

    /**
     * @brief Reports whether the last package load passed validation.
     */
    bool valid() const { return valid_; }

    /**
     * @brief Returns the most recent load, preparation or processing error.
     */
    const std::string& error() const { return error_; }

    /**
     * @brief Returns the stable packaged stock identifier.
     */
    const std::string& id() const { return identity_[0]; }

    /**
     * @brief Returns the packaged stock display name.
     */
    const std::string& name() const { return identity_[1]; }

    /**
     * @brief Returns the stock manufacturer recorded in the package.
     */
    const std::string& manufacturer() const { return identity_[2]; }

    /**
     * @brief Returns the packaged stock function, such as camera negative or print.
     */
    const std::string& function() const { return identity_[3]; }

    /**
     * @brief Returns the packaged colour or monochrome image classification.
     */
    const std::string& image_type() const { return identity_[4]; }

    /**
     * @brief Returns the producer's declared measurement-review status.
     */
    const std::string& source_status() const { return identity_[5]; }

    /**
     * @brief Returns the measurement schema version recorded in the package.
     */
    const std::string& schema_version() const { return identity_[6]; }

    /**
     * @brief Returns the opaque producer revision recorded at export.
     */
    const std::string& source_revision() const { return identity_[7]; }

    /**
     * @brief Returns the digest identifying the producer data used for this package.
     */
    const std::string& source_digest() const { return identity_[8]; }

    /**
     * @brief Returns the digest of the package's numeric export policy.
     */
    const std::string& policy_digest() const { return identity_[9]; }

    /**
     * @brief Returns the exporter version recorded in the package.
     */
    const std::string& importer_version() const { return identity_[10]; }

    /**
     * @brief Returns the package's typed native measurement series.
     */
    const std::vector<Series>& series() const { return series_; }

    /**
     * @brief Finds a series by variant, group and series identifier; returns null when absent.
     */
    const Series* find(const std::string& variant, const std::string& group, const std::string& series_id) const;

    /**
     * @brief Runtime conditions, variants and observations supplied by the package.
     * Kept as UTF-8 JSON, without duplicated numeric sample arrays.
     */
    const std::string& metadata_json() const { return metadata_; }

    /**
     * @brief Returns the loaded package size in bytes.
     */
    std::size_t file_bytes() const { return file_bytes_; }

private:
    bool valid_ = false;
    std::string error_;
    std::string identity_[11];
    std::vector<Series> series_;
    std::string metadata_;
    std::size_t file_bytes_ = 0;
};
