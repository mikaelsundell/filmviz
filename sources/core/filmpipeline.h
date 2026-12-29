// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file filmpipeline.h
 * @brief Loads runtime profiles and orchestrates spectral film processing in AP0.
 */

#include "compactprofileadapter.h"
#include "filmcolorresponse.h"
#include "filmdata.h"
#include "filmdirectdata.h"
#include "negativeprofile.h"
#include "printprofile.h"

#include <array>
#include <limits>
#include <memory>
#include <string>

class ColorTransform;
class FilmDensityCalibration;
class SpatialResponseModel;
class FilmDyeModel;
class FilmProcessor;
class FilmStock;
class GranularityModel;
class PrintFilmProcessor;
class PrintFilmStock;
class PrintViewer;
class MonochromePrintModel;
class SpectralIlluminant;
class SpectralReconstructor;

/**
 * @class FilmPipeline
 * @brief Production end-to-end spectral film pipeline derived from validated production.
 *
 * Input  : linear ACES2065-1 (AP0/D60)
 * Output : viewed print represented as linear ACES2065-1 (AP0/D60)
 *          plus a simple Rec.709/Gamma 2.4 preview.
 *
 * Important: the Rec.709 preview is only a matrix/transfer-function display
 * conversion. No ACES RRT/ODT is applied. The authoritative film result is the
 * viewed AP0 value returned by process().
 */
class FilmPipeline {
public:
    /**
     * @brief Profile selections, exposure controls and preparation options for the complete film pipeline.
     */
    struct Settings {
        int negative_adx_bits = 0;
        std::string resources_directory = "resources";
        std::string negative_profile;  // Empty selects the resource inventory default.
        std::string print_profile;

        // Optional explicit native assets. Empty resolves the catalog-selected package.
        CompactProfileSelection compact_negative;
        CompactProfileSelection compact_print;
        // Exact prepared caches, active only for compact comparisons. False
        // retains the native evaluation route as a verification reference.
        bool prepared_profile_tables = true;

        float middle_gray = 0.18f;
        // NaN selects the published zero-stop exposure for the negative.
        float negative_zero_stop_log_exposure = std::numeric_limits<float>::quiet_NaN();
        float exposure_stops = 0.0f;

        // Uniform exposure added before negative development, expressed as a
        // percentage of the calibrated middle-gray record exposure.
        float negative_flash_percent = 0.0f;

        // Push/pull is an explicit approximation because alternate-process
        // characteristic curves are not part of the active negative profiles.
        // Positive values increase negative contrast around the calibrated
        // middle-gray density.
        float push_pull_stops = 0.0f;

        // Signed empirical colour-separation trim. Zero selects the accepted
        // standard response, -4 is calibrated bypass, and positive values
        // progressively calm chromatic regions.
        float color_density = 0.0f;

        // Independent chroma-weighted negative-density depth. One preserves
        // the accepted response, zero removes chromatic darkening, and
        // negative values provide a controlled chromatic lift.
        float color_depth = FilmColorResponse::standard_color_depth;
        FilmColorResponse::Tuning color_response;

        // Profile-independent bleach-bypass look controls. Zero is normal
        // processing; one is the full modeled process look. The current
        // approximation preserves mean spectral density to avoid introducing
        // a large contrast shift: negative bypass adds a cool/cyan spectral
        // tilt, while print bypass contracts spectral colour differences.
        float negative_bleach_bypass = 0.0f;
        float print_bleach_bypass = 0.0f;

        float print_reference_status_a_density = 1.0f;
        float printer_temperature_kelvin = 3200.0f;

        // Linked printer-light offset. One point equals 0.025 LogE and is
        // added to all three record-specific light settings.
        float printer_light_master = 0.0f;

        // Uniform exposure added before print development, expressed as a
        // percentage of the neutral reference printer exposure.
        float print_flash_percent = 0.0f;

        // Traditional printer-light controls. 25/25/25 is the calibrated
        // neutral operating point. Each point changes the corresponding
        // print-record log exposure by 0.025.
        float printer_light_red = 25.0f;
        float printer_light_green = 25.0f;
        float printer_light_blue = 25.0f;

        float wavelength_min_nm = 380.0f;
        float wavelength_max_nm = 700.0f;
        float wavelength_step_nm = 5.0f;

        // NaN selects this print stock's explicit renderer-policy amplitudes.
        // Finite overrides are diagnostic controls, not native measurements.
        double print_cyan_amplitude = std::numeric_limits<double>::quiet_NaN();
        double print_magenta_amplitude = std::numeric_limits<double>::quiet_NaN();
        double print_yellow_amplitude = std::numeric_limits<double>::quiet_NaN();
    };

    /**
     * @brief Intermediate film measurements, viewed output RGB and per-pixel validity.
     */
    struct Result {
        FilmExposure negative_exposure;
        FilmExposure print_exposure;

        FilmDensity negative_status_m_density;
        FilmDensity calibrated_negative_density;
        FilmDensity color_response_negative_density;
        FilmDensity print_density;
        FilmDensity reversal_status_a_density;
        FilmDensity reversal_dye_coordinates;
        std::array<double, 3> reversal_model_residual = {};
        bool reversal_coordinate_projected = false;
        FilmDensity print_dye_coordinates;
        std::array<double, 3> print_model_residual = {};
        bool print_coordinate_solve = false;
        bool print_coordinate_projected = false;
        FilmDensity negative_granularity_sigma;
        FilmDensity print_granularity_sigma;

        // Mean-density diagnostics from the profile-independent bypass model.
        // These should remain close to zero because the process look preserves
        // mean spectral density instead of adding a neutral density veil.
        float negative_bleach_mean_density_delta = 0.0f;
        float print_bleach_mean_density_delta = 0.0f;

        std::array<float, 3> ap0 = { { 0.0f, 0.0f, 0.0f } };
        std::array<float, 3> rec709_linear_unclamped = { { 0.0f, 0.0f, 0.0f } };
        std::array<float, 3> rec709_gamma24 = { { 0.0f, 0.0f, 0.0f } };

        std::array<float, 3> negative_adx = {};

        bool valid = false;
    };

    /**
     * @brief Creates a FilmPipeline instance.
     */
    FilmPipeline();

    /**
     * @brief Releases resources owned by the FilmPipeline instance.
     */
    ~FilmPipeline();

    /**
     * @brief Disables copying because this object owns noncopyable processing state.
     */
    FilmPipeline(const FilmPipeline&) = delete;

    /**
     * @brief Disables assignment because this object owns noncopyable processing state.
     */
    FilmPipeline& operator=(const FilmPipeline&) = delete;

    /**
     * @brief Loads the selected runtime profiles and prepares the film-processing stages.
     */
    bool initialize();

    /**
     * @brief Loads the selected runtime profiles and prepares the film-processing stages.
     */
    bool initialize(const Settings& settings);

    /**
     * @brief Reports whether profile loading and pipeline preparation succeeded.
     */
    bool valid() const;

    /**
     * @brief Reports measured grain availability for the negative or print stage.
     */
    bool grain_available(bool print_stage = false) const;

    /**
     * @brief Reports measured MTF availability for the negative or print stage.
     */
    bool mtf_available(bool print_stage = false) const;

    /**
     * @brief Processes scene-linear AP0 through film development, printing and viewing.
     */
    Result process(const std::array<float, 3>& ap0_linear) const;

    /**
     * @brief Image-space effects such as halation need access to the developed film
     * path at the negative-exposure boundary. These helpers expose that
     * boundary without exposing stock/profile internals.
     */
    bool negative_exposure(const std::array<float, 3>& ap0_linear, FilmExposure& exposure) const;

    /**
     * @brief Diagnostic access to the exposure-separated rgb2spec scene factor used
     * immediately before D60 illumination.
     */
    bool scene_factor(const std::array<float, 3>& ap0_linear, SampledCurve& factor) const;

    /**
     * @brief Continues development and viewing from an existing negative exposure.
     */
    Result process_negative_exposure(const FilmExposure& negative_exposure) const;

    /**
     * @brief Image-grain boundary: perturb measured density coordinates before their
     * downstream calibration/development/viewing. Zero perturbations preserve
     * the baseline. This does not alter deterministic process()/LUT behavior.
     */
    Result process_density_noise(const Result& baseline, const FilmDensity& negative_noise,
                                 const FilmDensity& print_noise) const;

    /**
     * @brief Six measured sigmas followed by two 3x3 log-linear-output Jacobians,
     * already weighted by those sigmas. Matrix index = 6 + stage*9 + output*3 + record.
     */
    using GrainResponse = std::array<float, 24>;

    /**
     * @brief Computes density-noise sigmas and their local output-response Jacobians.
     */
    bool grain_response(const Result& baseline, bool rec709_gamma24, GrainResponse& response) const;

    /**
     * @brief Returns the settings used to configure this processing stage.
     */
    const Settings& settings() const;

    /**
     * @brief Returns the most recent load, preparation or processing error.
     */
    const std::string& error() const;

    /**
     * @brief Reports whether this pipeline uses the native packaged-profile path.
     */
    bool uses_compact_profiles() const;

    /**
     * @brief Builds the selected stocks' measured MTF response for image-space filtering.
     */
    bool spatial_response(SpatialResponseModel& model) const;

    /**
     * @brief Returns qualifications recorded while preparing the selected runtime profiles.
     */
    const std::vector<std::string>& preparation_notes() const { return preparation_notes_; }

    /**
     * @brief Returns the active Status-M-to-spectral-coordinate calibration, if present.
     */
    const FilmDensityCalibration* negative_density_calibration() const;

    /**
     * @brief Export the initialized measured/profile state for direct renderers.
     * Creative controls are intentionally not baked into this data.
     */
    bool direct_data(FilmDirectData& data) const;

private:
    SampledCurve load_minimum_negative_density_curve(const std::string& filename) const;

    SampledCurve density_from_print_records(const FilmDensity& record_density, Result* diagnostics = nullptr) const;

    static SampledCurve transmittance_from_density(const SampledCurve& density);

    SampledCurve reconstruct_scene_factor(const std::array<float, 3>& ap0_linear) const;

    FilmLogExposure relative_negative_log_exposure(const FilmExposure& exposure) const;

    static bool finite_rgb(const std::array<float, 3>& rgb);

    std::string resource_path(const std::string& filename) const;

    Settings settings_;
    std::string error_;
    std::vector<std::string> preparation_notes_;
    std::vector<std::array<float, 3>> prepared_print_density_;
    std::array<SampledCurve, 3> negative_mtf_, print_mtf_;
    bool valid_ = false;
    std::array<SampledCurve, 3> adx_weights_;
    bool prepare_adx(const SampledCurve& base_density);
    bool monochrome_ = false;
    bool reversal_ = false;
    bool negative_grain_available_ = false, print_grain_available_ = false;
    bool negative_mtf_available_ = false, print_mtf_available_ = false;
    float monochrome_minimum_density_ = 0.0f;

    std::unique_ptr<SpectralReconstructor> reconstructor_;
    std::unique_ptr<SpectralIlluminant> scene_illuminant_;
    std::unique_ptr<FilmStock> negative_stock_;
    std::unique_ptr<GranularityModel> granularity_model_;
    std::unique_ptr<FilmProcessor> negative_processor_;
    std::unique_ptr<FilmDyeModel> negative_dye_model_;
    std::unique_ptr<FilmDensityCalibration> negative_density_calibration_;
    std::unique_ptr<FilmColorResponse> color_response_;
    std::unique_ptr<PrintFilmStock> print_stock_;
    std::unique_ptr<PrintFilmProcessor> print_processor_;
    std::unique_ptr<class StatusADensityCoordinates> print_coordinates_;
    std::unique_ptr<PrintViewer> viewer_;
    std::unique_ptr<MonochromePrintModel> monochrome_print_model_;
    std::unique_ptr<class ColorReversalModel> color_reversal_model_;
    std::unique_ptr<ColorTransform> ap0_to_rec709_;

    FilmExposure reference_negative_exposure_;
    FilmDensity reference_negative_density_;
    FilmDensity reference_calibrated_negative_density_;
    SampledCurve reference_negative_transmittance_;
};
