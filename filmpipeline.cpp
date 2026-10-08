// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell.

#include "filmpipeline.h"

#include "bleachbypass.h"
#include "colorimetry.h"
#include "colortransform.h"
#include "displaygamutcompressor.h"
#include "filmcolorresponse.h"
#include "filmdensitycalibration.h"
#include "filmdyemodel.h"
#include "filmprocessor.h"
#include "filmstock.h"
#include "granularitymodel.h"
#include "monochromeprintmodel.h"
#include "printfilmprocessor.h"
#include "printfilmstock.h"
#include "printviewer.h"
#include "spectralilluminant.h"
#include "spectralreconstructor.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>

namespace {

constexpr double kRgb2SpecReferenceLuminance = 0.18;

}  // namespace

FilmPipeline::FilmPipeline() = default;
FilmPipeline::~FilmPipeline() = default;

bool
FilmPipeline::initialize()
{
    return initialize(Settings());
}

bool
FilmPipeline::initialize(const Settings& settings)
{
    settings_ = settings;
    error_.clear();
    valid_ = false;
    monochrome_ = false;
    monochrome_minimum_density_ = 0.0f;
    monochrome_print_model_.reset();

    const auto valid_unit_control = [](float value) { return std::isfinite(value) && value >= 0.0f && value <= 1.0f; };

    const auto valid_printer_light = [](float value) {
        return std::isfinite(value) && value >= 0.0f && value <= 50.0f;
    };

    if ((!PrintProfileCatalog::find(settings_.print_profile) && settings_.print_profile != "none")
        || !valid_unit_control(settings_.negative_bleach_bypass) || !valid_unit_control(settings_.print_bleach_bypass)
        || !std::isfinite(settings_.negative_flash_percent) || settings_.negative_flash_percent < 0.0f
        || settings_.negative_flash_percent > 25.0f || !std::isfinite(settings_.print_flash_percent)
        || settings_.print_flash_percent < 0.0f || settings_.print_flash_percent > 25.0f
        || !std::isfinite(settings_.printer_light_master) || !std::isfinite(settings_.color_density)
        || settings_.color_density < FilmColorResponse::minimum_trim
        || settings_.color_density > FilmColorResponse::maximum_trim || !std::isfinite(settings_.color_depth)
        || settings_.color_depth < FilmColorResponse::minimum_color_depth
        || settings_.color_depth > FilmColorResponse::maximum_color_depth
        || !FilmColorResponse::valid_tuning(settings_.color_response)
        || !valid_printer_light(settings_.printer_light_red + settings_.printer_light_master)
        || !valid_printer_light(settings_.printer_light_green + settings_.printer_light_master)
        || !valid_printer_light(settings_.printer_light_blue + settings_.printer_light_master)) {
        error_ = "invalid flash, colour-response, bleach-bypass or printer-light settings";
        return false;
    }

    const std::string rgb2spec_file = resource_path("spectral/reconstruction/ACES2065_1.spec");

    const NegativeProfileCatalog::Profile* negative_profile = NegativeProfileCatalog::find(settings_.negative_profile);

    if (!negative_profile) {
        error_ = "unknown negative profile: " + settings_.negative_profile;

        return false;
    }

    monochrome_ = negative_profile->monochrome;
    const auto* selected_print = PrintProfileCatalog::find(settings_.print_profile);
    if (selected_print && selected_print->monochrome != monochrome_) {
        error_ = "negative and print stock must both be colour or both be black and white";
        return false;
    }

    if (std::isnan(settings_.negative_zero_stop_log_exposure)) {
        settings_.negative_zero_stop_log_exposure = negative_profile->zero_stop_log_exposure;
    }

    if (!std::isfinite(settings_.negative_zero_stop_log_exposure)) {
        error_ = "invalid negative zero-stop log exposure";
        return false;
    }

    const PrintProfileCatalog::Profile* print_profile = settings_.print_profile == "none"
                                                            ? &PrintProfileCatalog::default_profile()
                                                            : PrintProfileCatalog::find(settings_.print_profile);

    const std::string negative_sensitivity_file = resource_path(negative_profile->resource_directory + "/"
                                                                + negative_profile->resource_prefix
                                                                + "_spectral_sensitivity_curves.csv");

    const std::string negative_characteristic_file = resource_path(
        negative_profile->resource_directory + "/"
        + (negative_profile->characteristic_filename.empty()
               ? negative_profile->resource_prefix + "_sensitometric_curves.csv"
               : negative_profile->characteristic_filename));

    const std::string negative_dye_file = resource_path(negative_profile->resource_directory + "/"
                                                        + negative_profile->resource_prefix
                                                        + "_spectral_dye_density_curves.csv");

    const std::string negative_granularity_file = resource_path(negative_profile->resource_directory + "/"
                                                                + negative_profile->resource_prefix
                                                                + "_diffuse_rms_granularity_curves.csv");

    const std::string print_sensitivity_file = resource_path(print_profile->resource_directory + "/"
                                                             + print_profile->sensitivity_filename);

    const std::string print_characteristic_file = resource_path(print_profile->resource_directory + "/"
                                                                + print_profile->characteristic_filename);

    const std::string print_dye_file = resource_path(print_profile->resource_directory + "/"
                                                     + print_profile->dye_density_filename);

    const std::string print_mtf_file = resource_path(print_profile->resource_directory + "/"
                                                     + print_profile->mtf_filename);

    const std::string print_granularity_file = resource_path(print_profile->resource_directory + "/"
                                                             + print_profile->granularity_filename);

    granularity_model_ = std::make_unique<GranularityModel>();

    if (!(monochrome_ && settings_.print_profile == "none"
              ? granularity_model_->load_negative_only(negative_granularity_file)
              : granularity_model_->load(negative_granularity_file, print_granularity_file))) {
        error_ = "could not initialize measured granularity resources";

        return false;
    }

    const std::string observer_file = resource_path("colorimetry/observers/CIE_xyz_1931_2deg.csv");

    const std::string d55_file = resource_path("colorimetry/illuminants/CIE_std_illum_D55.csv");

    reconstructor_ = std::make_unique<SpectralReconstructor>(rgb2spec_file);

    scene_illuminant_ = std::make_unique<SpectralIlluminant>(SpectralIlluminant::Standard::D60);

    negative_stock_ = std::make_unique<FilmStock>(negative_profile->display_name);

    if (!reconstructor_->valid() || !scene_illuminant_->valid()
        || !negative_stock_->load(negative_sensitivity_file, negative_characteristic_file)) {
        error_ = "could not initialize " + negative_profile->display_name + " negative resources";

        return false;
    }

    FilmProcessor::Settings negative_settings;

    negative_settings.exposure_stops = 0.0f;
    negative_settings.log_exposure_calibration = 0.0f;
    negative_settings.neutral_balance = false;
    negative_settings.wavelength_min_nm = settings_.wavelength_min_nm;
    negative_settings.wavelength_max_nm = settings_.wavelength_max_nm;
    negative_settings.wavelength_step_nm = settings_.wavelength_step_nm;

    negative_processor_ = std::make_unique<FilmProcessor>(nullptr, *negative_stock_, scene_illuminant_->curve(),
                                                          negative_settings);

    const std::array<float, 3> reference_ap0
        = { { settings_.middle_gray, settings_.middle_gray, settings_.middle_gray } };
    const SampledCurve reference_factor = reconstruct_scene_factor(reference_ap0);
    const SampledCurve reference_illuminated = scene_illuminant_->illuminate(reference_factor);
    reference_negative_exposure_ = negative_processor_->expose(reference_illuminated);
    reference_negative_density_ = negative_processor_->develop(
        FilmLogExposure { settings_.negative_zero_stop_log_exposure, settings_.negative_zero_stop_log_exposure,
                          settings_.negative_zero_stop_log_exposure });
    ap0_to_rec709_ = std::make_unique<ColorTransform>(ColorTransform::ColorSpace::ACES2065_1,
                                                      ColorTransform::TransferFunction::Linear,
                                                      ColorTransform::ColorSpace::Rec709,
                                                      ColorTransform::TransferFunction::Gamma24);
    if (monochrome_) {
        const auto& densities = negative_stock_->characteristic().red_density.y;
        if (densities.empty()) {
            error_ = "monochrome characteristic curve is empty";
            return false;
        }
        monochrome_minimum_density_ = *std::min_element(densities.begin(), densities.end());
        if (!(monochrome_minimum_density_ < reference_negative_density_.red)) {
            error_ = "monochrome minimum density must be below reference density";
            return false;
        }
        monochrome_print_model_.reset();
        if (settings_.print_profile != "none") {
            monochrome_print_model_ = std::make_unique<MonochromePrintModel>();
            if (!monochrome_print_model_->load(print_characteristic_file, settings_.middle_gray)) {
                error_ = "could not initialize black and white print characteristic curve";
                return false;
            }
        }
        negative_dye_model_.reset();
        negative_density_calibration_.reset();
        color_response_.reset();
        print_stock_.reset();
        print_processor_.reset();
        viewer_.reset();
        valid_ = true;
        return true;
    }

    negative_dye_model_ = std::make_unique<FilmDyeModel>();

    if (!negative_dye_model_->load_and_estimate(negative_dye_file, *negative_stock_, settings_.wavelength_min_nm,
                                                settings_.wavelength_max_nm, settings_.wavelength_step_nm,
                                                settings_.negative_zero_stop_log_exposure)) {
        error_ = "could not initialize " + negative_profile->display_name + " spectral dye model";

        return false;
    }

    print_stock_ = std::make_unique<PrintFilmStock>(print_profile->display_name);

    if (!print_stock_->load(print_sensitivity_file, print_characteristic_file, print_dye_file, print_mtf_file,
                            print_granularity_file)) {
        error_ = "could not initialize " + print_profile->display_name + " print-film resources";

        return false;
    }

    const SampledCurve reference_negative_spectral_density = negative_dye_model_->synthesize_density(
        reference_negative_density_);

    reference_negative_transmittance_ = transmittance_from_density(reference_negative_spectral_density);

    const SampledCurve minimum_negative_spectral_density = load_minimum_negative_density_curve(negative_dye_file);

    negative_density_calibration_ = std::make_unique<FilmDensityCalibration>(*negative_dye_model_,
                                                                             reference_negative_density_,
                                                                             minimum_negative_spectral_density);

    if (!reference_negative_spectral_density.valid() || !reference_negative_transmittance_.valid()
        || !minimum_negative_spectral_density.valid() || !negative_density_calibration_->valid()) {
        error_ = "could not initialize " + negative_profile->display_name + " Status-M density calibration";

        return false;
    }

    if (!negative_density_calibration_->calibrate(reference_negative_density_, reference_calibrated_negative_density_)) {
        error_ = "could not calibrate negative colour-response reference";
        return false;
    }

    color_response_ = std::make_unique<FilmColorResponse>(negative_dye_model_->diagnostics().minimum_record_density,
                                                          reference_calibrated_negative_density_);

    if (!color_response_->valid()) {
        error_ = "could not initialize negative colour-response model";
        return false;
    }

    const SampledCurve printer_illuminant
        = PrintFilmProcessor::make_blackbody_illuminant(settings_.printer_temperature_kelvin,
                                                        settings_.wavelength_min_nm, settings_.wavelength_max_nm,
                                                        settings_.wavelength_step_nm);

    PrintFilmProcessor::Settings print_settings;

    print_settings.exposure_stops = 0.0f;
    print_settings.log_exposure_calibration = 0.0f;
    print_settings.wavelength_min_nm = settings_.wavelength_min_nm;
    print_settings.wavelength_max_nm = settings_.wavelength_max_nm;
    print_settings.wavelength_step_nm = settings_.wavelength_step_nm;
    print_settings.reference_status_a_density = settings_.print_reference_status_a_density;
    print_settings.printer_light_red = settings_.printer_light_red + settings_.printer_light_master;
    print_settings.printer_light_green = settings_.printer_light_green + settings_.printer_light_master;
    print_settings.printer_light_blue = settings_.printer_light_blue + settings_.printer_light_master;

    print_processor_ = std::make_unique<PrintFilmProcessor>(*print_stock_, printer_illuminant,
                                                            reference_negative_transmittance_, print_settings);

    if (!print_processor_->valid()) {
        error_ = "could not initialize " + print_profile->display_name + " print processor";

        return false;
    }

    PrintViewer::Settings viewer_settings;

    viewer_settings.wavelength_min_nm = settings_.wavelength_min_nm;
    viewer_settings.wavelength_max_nm = settings_.wavelength_max_nm;
    viewer_settings.wavelength_step_nm = settings_.wavelength_step_nm;

    viewer_ = std::make_unique<PrintViewer>();

    if (!viewer_->load(observer_file, d55_file, viewer_settings)) {
        error_ = "could not initialize D55/CIE print viewer";

        return false;
    }

    valid_ = true;
    return true;
}

bool
FilmPipeline::valid() const
{
    return valid_;
}

FilmPipeline::Result
FilmPipeline::process(const std::array<float, 3>& ap0_linear) const
{
    FilmExposure exposure;

    if (!negative_exposure(ap0_linear, exposure)) {
        return Result();
    }

    return process_negative_exposure(exposure);
}

bool
FilmPipeline::negative_exposure(const std::array<float, 3>& ap0_linear, FilmExposure& exposure) const
{
    exposure = FilmExposure();

    if (!valid_) {
        return false;
    }

    const SampledCurve factor = reconstruct_scene_factor(ap0_linear);

    const SampledCurve illuminated = scene_illuminant_->illuminate(factor);

    if (!illuminated.valid()) {
        return false;
    }

    exposure = negative_processor_->expose(illuminated);

    return std::isfinite(exposure.red) && std::isfinite(exposure.green) && std::isfinite(exposure.blue);
}

bool
FilmPipeline::scene_factor(const std::array<float, 3>& ap0_linear, SampledCurve& factor) const
{
    factor = reconstruct_scene_factor(ap0_linear);

    return factor.valid();
}

FilmPipeline::Result
FilmPipeline::process_negative_exposure(const FilmExposure& negative_exposure) const
{
    Result result;

    FilmExposure flashed_negative_exposure = negative_exposure;

    const float negative_flash_scale = settings_.negative_flash_percent * 0.01f;

    flashed_negative_exposure.red += reference_negative_exposure_.red * negative_flash_scale;
    flashed_negative_exposure.green += reference_negative_exposure_.green * negative_flash_scale;
    flashed_negative_exposure.blue += reference_negative_exposure_.blue * negative_flash_scale;

    result.negative_exposure = flashed_negative_exposure;

    if (!valid_ || !std::isfinite(flashed_negative_exposure.red) || !std::isfinite(flashed_negative_exposure.green)
        || !std::isfinite(flashed_negative_exposure.blue)) {
        return result;
    }

    result.negative_status_m_density = negative_processor_->develop(
        relative_negative_log_exposure(flashed_negative_exposure));

    if (std::abs(settings_.push_pull_stops) > 1e-7f) {
        // No alternate-development measurements are available for the active
        // negative profile. Use an explicit contrast approximation around the
        // density: one push/pull stop changes slope by 2^0.2 (~14.9%).
        const float contrast = std::exp2(0.2f * settings_.push_pull_stops);

        result.negative_status_m_density.red
            = reference_negative_density_.red
              + contrast * (result.negative_status_m_density.red - reference_negative_density_.red);

        result.negative_status_m_density.green
            = reference_negative_density_.green
              + contrast * (result.negative_status_m_density.green - reference_negative_density_.green);

        result.negative_status_m_density.blue
            = reference_negative_density_.blue
              + contrast * (result.negative_status_m_density.blue - reference_negative_density_.blue);
    }

    result.negative_granularity_sigma = granularity_model_->negative_sigma(result.negative_status_m_density);

    return process_density_noise(result, FilmDensity(), FilmDensity());
}

FilmPipeline::Result
FilmPipeline::process_density_noise(const Result& baseline, const FilmDensity& negative_noise,
                                    const FilmDensity& print_noise) const
{
    Result result = baseline;
    result.valid = false;
    if (!valid_) return result;
    result.negative_status_m_density.red += negative_noise.red;
    result.negative_status_m_density.green += negative_noise.green;
    result.negative_status_m_density.blue += negative_noise.blue;

    if (monochrome_) {
        // Status M (blue) density is a single silver-image record. The three
        // mirrored CSV columns only adapt it to FilmStock's colour schema.
        const float density = result.negative_status_m_density.red;
        float signal = settings_.middle_gray
                       * std::pow(10.0f, density - reference_negative_density_.red);
        if (monochrome_print_model_) {
            const float nominal_print_density = monochrome_print_model_->density(
                density, reference_negative_density_.red, settings_.printer_light_blue,
                settings_.printer_light_master, settings_.print_flash_percent);
            const FilmDensity print_coordinate { nominal_print_density, nominal_print_density,
                                                 nominal_print_density };
            result.print_granularity_sigma = granularity_model_->print_sigma(print_coordinate);
            const float print_density = nominal_print_density + print_noise.red;
            result.print_density = { print_density, print_density, print_density };
            signal = monochrome_print_model_->viewed_signal(print_density);
        }
        if (!std::isfinite(signal)) return result;
        result.calibrated_negative_density = { density, density, density };
        result.color_response_negative_density = result.calibrated_negative_density;
        result.ap0 = { { std::max(signal, 0.0f), std::max(signal, 0.0f), std::max(signal, 0.0f) } };
        result.rec709_linear_unclamped = ap0_to_rec709_->transform_linear(result.ap0);
        result.rec709_gamma24 = ap0_to_rec709_->encode_transfer(
            DisplayGamutCompressor::compress_rec709(result.rec709_linear_unclamped));
        result.valid = finite_rgb(result.ap0) && finite_rgb(result.rec709_gamma24);
        return result;
    }

    if (!negative_density_calibration_->calibrate(result.negative_status_m_density,
                                                  result.calibrated_negative_density)) {
        return result;
    }

    FilmColorResponse::Settings color_settings;
    color_settings.tuning = settings_.color_response;
    color_settings.amount = FilmColorResponse::amount_from_trim(settings_.color_density);
    color_settings.color_depth = settings_.color_depth;
    result.color_response_negative_density = color_response_->apply(result.calibrated_negative_density, color_settings);

    SampledCurve negative_density = negative_dye_model_->synthesize_density(result.color_response_negative_density);

    const BleachBypass::Result negative_bypass = BleachBypass::apply_negative(negative_density,
                                                                              settings_.negative_bleach_bypass);

    if (!negative_bypass.valid) {
        return result;
    }

    negative_density = negative_bypass.spectral_density;

    result.negative_bleach_mean_density_delta = negative_bypass.mean_density_after
                                                - negative_bypass.mean_density_before;

    const SampledCurve negative_transmittance = transmittance_from_density(negative_density);

    if (!negative_transmittance.valid()) {
        return result;
    }

    if (settings_.print_profile == "none") {
        // Diagnostic positive view of the developed camera negative.
        //
        // Showing the physical negative transmittance directly is not useful
        // as an image preview: it is an inverted, strongly attenuated spectrum
        // and can convert to values near or below display black. Instead, map
        // the developed Status-M density relative to the calibrated zero-stop
        // reference back into a positive exposure-like signal:
        //
        //     signal = middle_gray * 10^(D - D_ref)
        //
        // A one-density-unit increase therefore becomes a 10x brighter
        // diagnostic signal, while the zero-stop reference remains at
        // middle gray. This bypasses the print stage entirely and preserves
        // the per-record density differences we want to inspect.
        const auto density_signal = [this](float density, float reference_density) {
            const float value = settings_.middle_gray * std::pow(10.0f, density - reference_density);

            return std::isfinite(value) ? std::max(0.0f, value) : 0.0f;
        };

        result.ap0 = {
            { density_signal(result.color_response_negative_density.red, reference_calibrated_negative_density_.red),
              density_signal(result.color_response_negative_density.green, reference_calibrated_negative_density_.green),
              density_signal(result.color_response_negative_density.blue, reference_calibrated_negative_density_.blue) }
        };

        result.rec709_linear_unclamped = ap0_to_rec709_->transform_linear(result.ap0);

        result.rec709_gamma24 = ap0_to_rec709_->encode_transfer(
            DisplayGamutCompressor::compress_rec709(result.rec709_linear_unclamped));

        result.valid = finite_rgb(result.ap0) && finite_rgb(result.rec709_gamma24)
                       && std::isfinite(result.negative_status_m_density.red)
                       && std::isfinite(result.negative_status_m_density.green)
                       && std::isfinite(result.negative_status_m_density.blue)
                       && std::isfinite(result.calibrated_negative_density.red)
                       && std::isfinite(result.calibrated_negative_density.green)
                       && std::isfinite(result.calibrated_negative_density.blue)
                       && std::isfinite(result.color_response_negative_density.red)
                       && std::isfinite(result.color_response_negative_density.green)
                       && std::isfinite(result.color_response_negative_density.blue)
                       && std::isfinite(result.negative_granularity_sigma.red)
                       && std::isfinite(result.negative_granularity_sigma.green)
                       && std::isfinite(result.negative_granularity_sigma.blue);

        return result;
    }

    FilmExposure print_exposure = print_processor_->expose(negative_transmittance);

    const float print_flash_scale = settings_.print_flash_percent * 0.01f;
    const FilmExposure& neutral_print_exposure = print_processor_->balance().neutral_reference_exposure;

    print_exposure.red += neutral_print_exposure.red * print_flash_scale;
    print_exposure.green += neutral_print_exposure.green * print_flash_scale;
    print_exposure.blue += neutral_print_exposure.blue * print_flash_scale;

    result.print_exposure = print_exposure;

    result.print_density = print_processor_->develop(print_processor_->log_exposure(print_exposure));

    result.print_granularity_sigma = granularity_model_->print_sigma(result.print_density);

    result.print_density.red += print_noise.red;
    result.print_density.green += print_noise.green;
    result.print_density.blue += print_noise.blue;

    SampledCurve print_density = density_from_print_records(result.print_density);

    const BleachBypass::Result print_bypass = BleachBypass::apply_print(print_density, settings_.print_bleach_bypass);

    if (!print_bypass.valid) {
        return result;
    }

    print_density = print_bypass.spectral_density;

    result.print_bleach_mean_density_delta = print_bypass.mean_density_after - print_bypass.mean_density_before;

    const SampledCurve print_transmittance = transmittance_from_density(print_density);

    if (!print_transmittance.valid()) {
        return result;
    }

    const PrintViewer::Result viewed = viewer_->view(print_transmittance);

    result.ap0 = viewed.aces2065_1;

    result.rec709_linear_unclamped = ap0_to_rec709_->transform_linear(result.ap0);

    result.rec709_gamma24 = ap0_to_rec709_->encode_transfer(
        DisplayGamutCompressor::compress_rec709(result.rec709_linear_unclamped));

    result.valid = finite_rgb(result.ap0) && finite_rgb(result.rec709_gamma24)
                   && std::isfinite(result.negative_status_m_density.red)
                   && std::isfinite(result.negative_status_m_density.green)
                   && std::isfinite(result.negative_status_m_density.blue)
                   && std::isfinite(result.calibrated_negative_density.red)
                   && std::isfinite(result.calibrated_negative_density.green)
                   && std::isfinite(result.calibrated_negative_density.blue)
                   && std::isfinite(result.color_response_negative_density.red)
                   && std::isfinite(result.color_response_negative_density.green)
                   && std::isfinite(result.color_response_negative_density.blue)
                   && std::isfinite(result.print_density.red) && std::isfinite(result.print_density.green)
                   && std::isfinite(result.print_density.blue) && std::isfinite(result.negative_granularity_sigma.red)
                   && std::isfinite(result.negative_granularity_sigma.green)
                   && std::isfinite(result.negative_granularity_sigma.blue)
                   && std::isfinite(result.print_granularity_sigma.red)
                   && std::isfinite(result.print_granularity_sigma.green)
                   && std::isfinite(result.print_granularity_sigma.blue);

    return result;
}

const FilmPipeline::Settings&
FilmPipeline::settings() const
{
    return settings_;
}

const std::string&
FilmPipeline::error() const
{
    return error_;
}

const FilmDensityCalibration*
FilmPipeline::negative_density_calibration() const
{
    return negative_density_calibration_.get();
}

bool
FilmPipeline::direct_data(FilmDirectData& data) const
{
    data = FilmDirectData();

    if (!valid_ || !reconstructor_ || !scene_illuminant_ || !negative_stock_
        || (!monochrome_ && (!negative_dye_model_ || !negative_density_calibration_
                             || !print_stock_ || !print_processor_ || !viewer_))) {
        return false;
    }

    if (!reconstructor_->copy_model_data(data.rgb2spec_resolution, data.rgb2spec_scale, data.rgb2spec_data,
                                         data.rgb2spec_forward_count, data.rgb2spec_forward)) {
        return false;
    }

    data.wavelength_min_nm = settings_.wavelength_min_nm;
    data.wavelength_step_nm = settings_.wavelength_step_nm;
    data.spectral_count = static_cast<std::uint32_t>(
        std::floor((settings_.wavelength_max_nm - settings_.wavelength_min_nm) / settings_.wavelength_step_nm + 0.5f)
        + 1.0f);

    if (monochrome_) {
        const auto& sensitivity = negative_stock_->sensitivity();
        const SampledCurve illumination = scene_illuminant_->curve();
        for (std::uint32_t i = 0; i < data.spectral_count; ++i) {
            const float wavelength = data.wavelength_min_nm + i * data.wavelength_step_nm;
            const float log_sensitivity = sensitivity.red_sensitive_log.sample(wavelength, -20.0f);
            const float weight = illumination.sample(wavelength, 0.0f)
                                 * std::pow(10.0f, log_sensitivity) * data.wavelength_step_nm;
            data.negative_exposure_samples.insert(data.negative_exposure_samples.end(),
                                                  { wavelength, weight, weight, weight });
        }
        const std::size_t spectral_values = static_cast<std::size_t>(data.spectral_count) * 4u;
        data.negative_density_samples.assign(spectral_values, 0.0f);
        data.status_m_samples.assign(spectral_values, 0.0f);
        data.print_exposure_samples.assign(spectral_values, 0.0f);
        data.print_density_samples.assign(spectral_values, 0.0f);
        data.viewer_ap0_samples.assign(spectral_values, 0.0f);
        const SampledCurve& curve = negative_stock_->characteristic().red_density;
        for (std::size_t i = 0; i < curve.x.size(); ++i) {
            data.characteristic_points.push_back(curve.x[i]);
            data.characteristic_points.push_back(curve.y[i]);
        }
        for (auto& characteristic : data.negative_characteristic)
            characteristic = { 0u, static_cast<std::uint32_t>(curve.x.size()) };
        if (monochrome_print_model_) {
            const SampledCurve& print_curve = monochrome_print_model_->characteristic();
            const std::uint32_t offset = static_cast<std::uint32_t>(data.characteristic_points.size() / 2u);
            for (std::size_t i = 0; i < print_curve.x.size(); ++i) {
                data.characteristic_points.push_back(print_curve.x[i]);
                data.characteristic_points.push_back(print_curve.y[i]);
            }
            for (auto& characteristic : data.print_characteristic)
                characteristic = { offset, static_cast<std::uint32_t>(print_curve.x.size()) };
            data.print_target_log_exposure = { { monochrome_print_model_->reference_log_exposure(), 0.0f, 0.0f } };
            data.calibration_minimum_status_m = { { monochrome_print_model_->minimum_density(), 0.0f, 0.0f } };
        } else {
            for (auto& characteristic : data.print_characteristic)
                characteristic = data.negative_characteristic[0];
        }
        constexpr int granularity_samples = 256;
        for (int i = 0; i < granularity_samples; ++i) {
            const float density = data.granularity_density_min
                                  + (data.granularity_density_max - data.granularity_density_min)
                                        * i / (granularity_samples - 1.0f);
            const FilmDensity coordinate { density, density, density };
            const float sigma = granularity_model_->negative_sigma(coordinate).red;
            data.negative_granularity_samples.insert(data.negative_granularity_samples.end(),
                                                     { sigma, sigma, sigma, 0.0f });
            const float print_sigma = monochrome_print_model_
                                          ? granularity_model_->print_sigma(coordinate).red : 0.0f;
            data.print_granularity_samples.insert(data.print_granularity_samples.end(),
                                                  { print_sigma, print_sigma, print_sigma, 0.0f });
        }
        data.reference_negative_exposure = { { reference_negative_exposure_.red,
                                               reference_negative_exposure_.green,
                                               reference_negative_exposure_.blue } };
        data.reference_negative_density = { { reference_negative_density_.red,
                                              reference_negative_density_.green,
                                              reference_negative_density_.blue } };
        data.minimum_negative_coordinate = { { monochrome_minimum_density_, monochrome_minimum_density_,
                                                monochrome_minimum_density_ } };
        return data.valid();
    }

    const auto sample_log_linear = [](const SampledCurve& curve, float wavelength) {
        if (!curve.valid() || wavelength < curve.x.front() || wavelength > curve.x.back()) {
            return 0.0f;
        }
        return std::pow(10.0f, curve.sample(wavelength, -20.0f));
    };

    const auto& negative_sensitivity = negative_stock_->sensitivity();
    const auto& print_sensitivity = print_stock_->sensitivity();
    const auto& print_dye = print_stock_->dye_density();
    const SampledCurve scene_illuminant = scene_illuminant_->curve();

    for (std::uint32_t i = 0; i < data.spectral_count; ++i) {
        const float wavelength = data.wavelength_min_nm + static_cast<float>(i) * data.wavelength_step_nm;
        const float scene = scene_illuminant.sample(wavelength, 0.0f);

        data.negative_exposure_samples.insert(
            data.negative_exposure_samples.end(),
            { wavelength,
              scene * sample_log_linear(negative_sensitivity.red_sensitive_log, wavelength) * data.wavelength_step_nm,
              scene * sample_log_linear(negative_sensitivity.green_sensitive_log, wavelength) * data.wavelength_step_nm,
              scene * sample_log_linear(negative_sensitivity.blue_sensitive_log, wavelength)
                  * data.wavelength_step_nm });

        data.negative_density_samples.insert(
            data.negative_density_samples.end(),
            { negative_dye_model_->minimum_density().sample(wavelength, 0.0f),
              negative_dye_model_->cyan_basis_per_record_density().sample(wavelength, 0.0f),
              negative_dye_model_->magenta_basis_per_record_density().sample(wavelength, 0.0f),
              negative_dye_model_->yellow_basis_per_record_density().sample(wavelength, 0.0f) });

        data.status_m_samples.insert(data.status_m_samples.end(),
                                     { static_cast<float>(StatusMDensitometer::weight(0, wavelength)),
                                       static_cast<float>(StatusMDensitometer::weight(1, wavelength)),
                                       static_cast<float>(StatusMDensitometer::weight(2, wavelength)), 0.0f });

        data.print_exposure_samples.insert(
            data.print_exposure_samples.end(),
            { sample_log_linear(print_sensitivity.cyan_forming_log, wavelength) * data.wavelength_step_nm,
              sample_log_linear(print_sensitivity.magenta_forming_log, wavelength) * data.wavelength_step_nm,
              sample_log_linear(print_sensitivity.yellow_forming_log, wavelength) * data.wavelength_step_nm,
              reference_negative_transmittance_.sample(wavelength, 0.0f) });

        data.print_density_samples.insert(
            data.print_density_samples.end(),
            { static_cast<float>(settings_.print_cyan_amplitude) * print_dye.cyan_density.sample(wavelength, 0.0f),
              static_cast<float>(settings_.print_magenta_amplitude) * print_dye.magenta_density.sample(wavelength, 0.0f),
              static_cast<float>(settings_.print_yellow_amplitude) * print_dye.yellow_density.sample(wavelength, 0.0f),
              0.0f });

        SampledCurve impulse;
        impulse.x.reserve(data.spectral_count);
        impulse.y.assign(data.spectral_count, 0.0f);
        for (std::uint32_t j = 0; j < data.spectral_count; ++j) {
            impulse.x.push_back(data.wavelength_min_nm + static_cast<float>(j) * data.wavelength_step_nm);
        }
        impulse.y[i] = 1.0f;
        const auto contribution = viewer_->view(impulse).aces2065_1;
        data.viewer_ap0_samples.insert(data.viewer_ap0_samples.end(),
                                       { contribution[0], contribution[1], contribution[2], 0.0f });
    }

    const auto append_curve = [&data](const SampledCurve& curve) {
        FilmDirectData::Curve result;
        result.offset = static_cast<std::uint32_t>(data.characteristic_points.size() / 2u);
        result.count = static_cast<std::uint32_t>(curve.x.size());
        for (std::size_t i = 0; i < curve.x.size(); ++i) {
            data.characteristic_points.push_back(curve.x[i]);
            data.characteristic_points.push_back(curve.y[i]);
        }
        return result;
    };

    const auto& negative_curves = negative_stock_->characteristic();
    data.negative_characteristic[0] = append_curve(negative_curves.red_density);
    data.negative_characteristic[1] = append_curve(negative_curves.green_density);
    data.negative_characteristic[2] = append_curve(negative_curves.blue_density);
    const auto& print_curves = print_stock_->characteristic();
    data.print_characteristic[0] = append_curve(print_curves.red_density);
    data.print_characteristic[1] = append_curve(print_curves.green_density);
    data.print_characteristic[2] = append_curve(print_curves.blue_density);

    constexpr int granularity_samples = 256;
    for (int i = 0; i < granularity_samples; ++i) {
        const float density = data.granularity_density_min
                              + (data.granularity_density_max - data.granularity_density_min) * static_cast<float>(i)
                                    / static_cast<float>(granularity_samples - 1);
        const FilmDensity coordinate = { density, density, density };
        const FilmDensity negative_sigma = granularity_model_->negative_sigma(coordinate);
        const FilmDensity print_sigma = granularity_model_->print_sigma(coordinate);
        data.negative_granularity_samples.insert(data.negative_granularity_samples.end(),
                                                 { negative_sigma.red, negative_sigma.green, negative_sigma.blue,
                                                   0.0f });
        data.print_granularity_samples.insert(data.print_granularity_samples.end(),
                                              { print_sigma.red, print_sigma.green, print_sigma.blue, 0.0f });
    }

    data.reference_negative_exposure = { { reference_negative_exposure_.red, reference_negative_exposure_.green,
                                           reference_negative_exposure_.blue } };
    data.reference_negative_density
        = { { reference_negative_density_.red, reference_negative_density_.green, reference_negative_density_.blue } };

    const auto& diagnostics = negative_dye_model_->diagnostics();
    data.minimum_negative_coordinate = { { diagnostics.minimum_record_density.red,
                                           diagnostics.minimum_record_density.green,
                                           diagnostics.minimum_record_density.blue } };
    data.neutral_negative_increment
        = { { reference_calibrated_negative_density_.red - diagnostics.minimum_record_density.red,
              reference_calibrated_negative_density_.green - diagnostics.minimum_record_density.green,
              reference_calibrated_negative_density_.blue - diagnostics.minimum_record_density.blue } };

    const auto copy_vec3 = [](const FilmDensityCalibration::Vec3& source, std::array<float, 3>& destination) {
        for (int i = 0; i < 3; ++i) {
            destination[i] = static_cast<float>(source[i]);
        }
    };
    copy_vec3(negative_density_calibration_->zero_target(), data.calibration_zero_target);
    copy_vec3(negative_density_calibration_->zero_measured(), data.calibration_zero_measured);
    copy_vec3(negative_density_calibration_->minimum_status_m(), data.calibration_minimum_status_m);
    const auto& jacobian = negative_density_calibration_->zero_jacobian();
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            data.calibration_zero_jacobian[row * 3 + column] = static_cast<float>(jacobian[row][column]);
        }
    }

    const auto& target = print_processor_->balance().target_log_exposure;
    data.print_target_log_exposure = { { target.red, target.green, target.blue } };

    return data.valid();
}

SampledCurve
FilmPipeline::load_minimum_negative_density_curve(const std::string& filename) const
{
    SampledCurve result;

    std::ifstream file(filename.c_str());

    if (!file) {
        return result;
    }

    std::string line;
    bool first = true;

    while (std::getline(file, line)) {
        if (first) {
            first = false;
            continue;
        }

        if (line.empty()) {
            continue;
        }

        std::stringstream stream(line);
        std::string wavelength_field;
        std::string minimum_field;

        if (!std::getline(stream, wavelength_field, ',') || !std::getline(stream, minimum_field, ',')) {
            continue;
        }

        try {
            const float wavelength = std::stof(wavelength_field);

            const float density = std::stof(minimum_field);

            if (!std::isfinite(wavelength) || !std::isfinite(density)) {
                continue;
            }

            result.x.push_back(wavelength);

            result.y.push_back(density);
        } catch (...) {}
    }

    return result.valid() ? result : SampledCurve();
}

SampledCurve
FilmPipeline::density_from_print_records(const FilmDensity& record_density) const
{
    SampledCurve result;

    if (!print_stock_) {
        return result;
    }

    const auto& dye = print_stock_->dye_density();

    for (float wavelength = settings_.wavelength_min_nm; wavelength <= settings_.wavelength_max_nm + 0.001f;
         wavelength += settings_.wavelength_step_nm) {
        const float c = dye.cyan_density.sample(wavelength, std::numeric_limits<float>::quiet_NaN());

        const float m = dye.magenta_density.sample(wavelength, std::numeric_limits<float>::quiet_NaN());

        const float y = dye.yellow_density.sample(wavelength, std::numeric_limits<float>::quiet_NaN());

        if (!std::isfinite(c) || !std::isfinite(m) || !std::isfinite(y)) {
            return SampledCurve();
        }

        const double density
            = settings_.print_cyan_amplitude * static_cast<double>(record_density.red) * static_cast<double>(c)
              + settings_.print_magenta_amplitude * static_cast<double>(record_density.green) * static_cast<double>(m)
              + settings_.print_yellow_amplitude * static_cast<double>(record_density.blue) * static_cast<double>(y);

        result.x.push_back(wavelength);

        result.y.push_back(static_cast<float>(std::max(0.0, density)));
    }

    return result;
}

SampledCurve
FilmPipeline::transmittance_from_density(const SampledCurve& density)
{
    SampledCurve result;

    if (!density.valid()) {
        return result;
    }

    result.x = density.x;

    result.y.reserve(density.y.size());

    for (float value : density.y) {
        result.y.push_back(std::pow(10.0f, -value));
    }

    return result;
}

SampledCurve
FilmPipeline::reconstruct_scene_factor(const std::array<float, 3>& ap0_linear) const
{
    if (!reconstructor_ || !reconstructor_->valid()) {
        return SampledCurve();
    }

    std::array<float, 3> reconstruction_ap0 = ap0_linear;

    float scene_exposure_scale = 1.0f;

    const std::array<double, 3> ap0 = { { static_cast<double>(ap0_linear[0]), static_cast<double>(ap0_linear[1]),
                                          static_cast<double>(ap0_linear[2]) } };

    const double luminance = Colorimetry::ap0_to_xyz_d60(ap0).y;

    if (std::isfinite(luminance) && luminance > kRgb2SpecReferenceLuminance) {
        scene_exposure_scale = static_cast<float>(luminance / kRgb2SpecReferenceLuminance);

        for (float& component : reconstruction_ap0) {
            component /= scene_exposure_scale;
        }
    }

    auto spectrum = reconstructor_->reconstruct(reconstruction_ap0, SpectralReconstructor::Method::Optimized);

    spectrum.scale *= scene_exposure_scale;

    return reconstructor_->sample(spectrum, settings_.wavelength_min_nm, settings_.wavelength_max_nm,
                                  settings_.wavelength_step_nm);
}

FilmLogExposure
FilmPipeline::relative_negative_log_exposure(const FilmExposure& exposure) const
{
    FilmLogExposure result;

    constexpr float log10_two = 0.3010299956639812f;

    const float exposure_offset = settings_.exposure_stops * log10_two;

    result.red = settings_.negative_zero_stop_log_exposure + exposure_offset
                 + std::log10(std::max(exposure.red, 1e-20f) / std::max(reference_negative_exposure_.red, 1e-20f));

    result.green = settings_.negative_zero_stop_log_exposure + exposure_offset
                   + std::log10(std::max(exposure.green, 1e-20f)
                                / std::max(reference_negative_exposure_.green, 1e-20f));

    result.blue = settings_.negative_zero_stop_log_exposure + exposure_offset
                  + std::log10(std::max(exposure.blue, 1e-20f) / std::max(reference_negative_exposure_.blue, 1e-20f));

    return result;
}

bool
FilmPipeline::finite_rgb(const std::array<float, 3>& rgb)
{
    return std::isfinite(rgb[0]) && std::isfinite(rgb[1]) && std::isfinite(rgb[2]);
}

std::string
FilmPipeline::resource_path(const std::string& filename) const
{
    return (std::filesystem::path(settings_.resources_directory) / filename).string();
}

bool
FilmPipeline::grain_response(const Result& baseline, bool rec709_gamma24, GrainResponse& response) const
{
    response = {};
    if (!baseline.valid) return false;
    response[0] = baseline.negative_granularity_sigma.red;
    response[1] = baseline.negative_granularity_sigma.green;
    response[2] = baseline.negative_granularity_sigma.blue;
    response[3] = baseline.print_granularity_sigma.red;
    response[4] = baseline.print_granularity_sigma.green;
    response[5] = baseline.print_granularity_sigma.blue;
    constexpr float step = 0.002f;
    const auto log_output = [rec709_gamma24](const Result& result, int channel) {
        const float linear = rec709_gamma24
            ? std::pow(std::max(0.0f, result.rec709_gamma24[channel]), 2.4f) : result.ap0[channel];
        return std::log(std::max(1e-6f, linear));
    };
    for (int stage = 0; stage < 2; ++stage) {
        if (stage == 1 && settings_.print_profile == "none") continue;
        for (int record = 0; record < 3; ++record) {
            FilmDensity plus, minus;
            float* p[3] = { &plus.red, &plus.green, &plus.blue };
            float* m[3] = { &minus.red, &minus.green, &minus.blue };
            *p[record] = step;
            *m[record] = -step;
            const Result high = process_density_noise(baseline, stage == 0 ? plus : FilmDensity(),
                                                      stage == 1 ? plus : FilmDensity());
            const Result low = process_density_noise(baseline, stage == 0 ? minus : FilmDensity(),
                                                     stage == 1 ? minus : FilmDensity());
            if (!high.valid || !low.valid) return false;
            for (int output = 0; output < 3; ++output) {
                const float derivative = (log_output(high, output) - log_output(low, output)) / (2.0f * step);
                const float value = derivative * response[stage*3 + record];
                if (!std::isfinite(value)) return false;
                response[6 + stage*9 + output*3 + record] = value;
            }
        }
    }
    return true;
}
