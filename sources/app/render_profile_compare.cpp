// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "adobergbtable.h"
#include "filmpipeline.h"
#include "inputtransform.h"
#include "lut3d.h"
#include "ocioconfig.h"
#include "prophotorgbtable.h"
#include "spectralreconstructor.h"
#include "threading.h"
#include <OpenImageIO/imageio.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <vector>

namespace {
using Json = nlohmann::json;
using RGB = std::array<float, 3>;
namespace OCIO = OCIO_NAMESPACE;
struct Metric {
    double maximum = 0, squared = 0;
    std::size_t count = 0;
    void add(const RGB& a, const RGB& b, bool bounded = true)
    {
        for (int c = 0; c < 3; ++c) {
            if (!std::isfinite(a[c]) || !std::isfinite(b[c]))
                throw std::runtime_error("Nonfinite render result");
            const double error = bounded ? std::clamp(double(a[c]), 0.0, 1.0) - std::clamp(double(b[c]), 0.0, 1.0)
                                         : double(a[c]) - double(b[c]);
            maximum = std::max(maximum, std::abs(error));
            squared += error * error;
            ++count;
        }
    }
    Json json() const
    {
        return { { "maximum_absolute", maximum },
                 { "rms", std::sqrt(squared / std::max<std::size_t>(1, count)) },
                 { "components", count } };
    }
};
void
write(const std::filesystem::path& path, const std::vector<RGB>& pixels, int width, int height)
{
    auto output = OIIO::ImageOutput::create(path.string());
    OIIO::ImageSpec spec(width, height, 3, OIIO::TypeDesc::FLOAT);
    spec.attribute("oiio:ColorSpace", "Gamma 2.4 Encoded Rec.709");
    if (!output || !output->open(path.string(), spec) || !output->write_image(OIIO::TypeDesc::FLOAT, pixels.data())
        || !output->close())
        throw std::runtime_error("Cannot write comparison image");
}
struct Route {
    std::string id;
    OCIO::ConstCPUProcessorRcPtr pre, inverse_pre, table, float_table, post;
    std::vector<RGB> pixels, difference, mask, clipped_native;
    Metric all, inside, unbounded, clipping_only, quantization_only, interpolation_only;
    std::size_t outside = 0;
    bool adobe_rgbtable = false;
    bool prophoto = false;
    std::size_t outside_numerical = 0;
    double largest_domain_excursion = 0;
};
}  // namespace
int
main(int argc, char** argv)
{
    try {
        if (argc != 3)
            throw std::runtime_error("usage: filmviz_render_compare config.json output-directory");
        Json config;
        std::ifstream(argv[1]) >> config;
        const std::filesystem::path directory = argv[2];
        if (config.value("mode", "compare") == "probe-points") {
            FilmPipeline::Settings settings;
            settings.resources_directory = config.at("resources");
            settings.negative_profile = config.at("negative");
            settings.print_profile = config.at("print");
            FilmPipeline pipeline;
            if (!pipeline.initialize(settings))
                throw std::runtime_error(pipeline.error());
            const ProPhotoRGBTable prophoto;
            const auto space = config.value("input", std::string("sRGB Encoded Rec.709 (sRGB)"));
            const auto processor = FilmvizOCIO::catalog(settings.resources_directory)
                                       .config
                                       ->getProcessor(space == "prophoto" ? "ACES2065-1" : space.c_str(), "ACES2065-1")
                                       ->getDefaultCPUProcessor();
            const std::string spec_file = (std::filesystem::path(settings.resources_directory)
                                           / "spectral/reconstruction/ACES2065_1.spec")
                                              .string();
            SpectralReconstructor reconstruction(spec_file);
            std::unique_ptr<RGB2Spec, decltype(&rgb2spec_free)> forward(rgb2spec_load(spec_file.c_str()),
                                                                        &rgb2spec_free);
            Json rows = Json::array();
            const auto triple = [](const auto& value) { return Json::array({ value.red, value.green, value.blue }); };
            for (const auto& point : config.at("points")) {
                auto input = point.get<RGB>();
                auto ap0 = input;
                if (space == "prophoto")
                    ap0 = prophoto.to_ap0(input);
                else
                    processor->applyRGB(ap0.data());
                const auto result = pipeline.process(ap0);
                SampledCurve spectrum;
                if (!result.valid || !pipeline.scene_factor(ap0, spectrum))
                    throw std::runtime_error("Invalid diagnostic point");
                Json reconstruction_diagnostics = Json::object();
                const auto xyz = Colorimetry::ap0_to_xyz_d60({ double(ap0[0]), double(ap0[1]), double(ap0[2]) });
                if (forward && xyz.y > 0) {
                    const float intensity = float(xyz.y / 0.18);
                    RGB normalized = ap0;
                    for (float& channel : normalized)
                        channel /= intensity;
                    for (const auto method :
                         { SpectralReconstructor::Method::Lookup, SpectralReconstructor::Method::Optimized }) {
                        auto packet = reconstruction.reconstruct(normalized, method);
                        RGB recovered = { 0, 0, 0 };
                        const int count = int(forward->nfine);
                        const float* wavelengths = forward->fwd;
                        const float* weights = forward->fwd + count;
                        for (int i = 0; i < count; ++i) {
                            const float value = rgb2spec_eval_precise(packet.coeff, 360.f + 470.f * wavelengths[i]);
                            for (int channel = 0; channel < 3; ++channel)
                                recovered[channel] += weights[channel * count + i] * value * packet.scale * intensity;
                        }
                        reconstruction_diagnostics[method == SpectralReconstructor::Method::Lookup ? "lookup"
                                                                                                   : "optimized"]
                            = { { "recovered_ap0", recovered },
                                { "coefficients", RGB { packet.coeff[0], packet.coeff[1], packet.coeff[2] } } };
                    }
                }
                rows.push_back({ { "input", input },
                                 { "ap0", ap0 },
                                 { "reconstruction", reconstruction_diagnostics },
                                 { "prophoto", prophoto.from_ap0(ap0) },
                                 { "spectrum", spectrum.y },
                                 { "negative_exposure", triple(result.negative_exposure) },
                                 { "negative_status_m", triple(result.negative_status_m_density) },
                                 { "calibrated_negative", triple(result.calibrated_negative_density) },
                                 { "print_density", triple(result.print_density) },
                                 { "reversal_status_a", triple(result.reversal_status_a_density) },
                                 { "preview", result.rec709_gamma24 } });
            }
            std::filesystem::create_directories(directory);
            std::ofstream(directory / "points.json") << rows.dump(2) << '\n';
            return 0;
        }
        if (config.value("mode", "compare") == "sample-prophoto") {
            if (std::filesystem::exists(directory))
                throw std::runtime_error("Use a new ProPhoto sampling directory");
            std::filesystem::create_directories(directory);
            FilmPipeline::Settings settings;
            settings.resources_directory = config.at("resources");
            settings.negative_profile = config.at("negative");
            settings.print_profile = config.at("print");
            FilmPipeline pipeline;
            if (!pipeline.initialize(settings))
                throw std::runtime_error(pipeline.error());
            const ProPhotoRGBTable prophoto;
            const auto decoder = FilmvizOCIO::catalog(settings.resources_directory)
                                     .config->getProcessor("Gamma 2.4 Encoded Rec.709", "ACES2065-1")
                                     ->getDefaultCPUProcessor();
            FilmvizThreading::set_thread_count(config.value("threads", 4));
            const int divisions = config.value("divisions", 32);
            if (divisions < 2 || divisions > 65)
                throw std::runtime_error("Diagnostic cube divisions must be 2..65");
            Lut3D lut;
            if (!lut.generate(divisions,
                              [&](const RGB& input, RGB& output) {
                                  const auto result = pipeline.process(prophoto.to_ap0(input));
                                  if (!result.valid)
                                      return false;
                                  auto ap0 = result.rec709_gamma24;
                                  decoder->applyRGB(ap0.data());
                                  output = prophoto.from_ap0(ap0);
                                  return true;
                              })
                || !lut.write_cube((directory / "sample.cube").string(), "ProPhoto RGBTable diagnostic"))
                throw std::runtime_error("ProPhoto native sampling failed");
            return 0;
        }
        const ProPhotoRGBTable prophoto;
        if (std::filesystem::exists(directory / "report.json"))
            throw std::runtime_error("Use a new comparison output directory");
        std::filesystem::create_directories(directory);
        auto input = OIIO::ImageInput::open(config.at("input_image").get<std::string>());
        if (!input)
            throw std::runtime_error("Cannot read comparison input");
        const auto spec = input->spec();
        if (spec.nchannels != 3 || spec.depth != 1)
            throw std::runtime_error("Expected a three-channel 2D image");
        std::vector<RGB> encoded(spec.width * spec.height);
        if (!input->read_image(0, 0, 0, 3, OIIO::TypeDesc::FLOAT, encoded.data()))
            throw std::runtime_error("Cannot read input pixels");
        input->close();
        const auto resources = config.at("resources").get<std::string>();
        const auto ocio = FilmvizOCIO::catalog(resources).config;
        InputTransform::Encoding encoding;
        if (!InputTransform::parse_encoding(config.at("input").get<std::string>(), encoding, resources))
            throw std::runtime_error("Unknown input encoding");
        const InputTransform transform(encoding, resources);
        const bool adobe_buffer = config.value("adobe_rgbtable_buffer", false);
        if (adobe_buffer && config.at("input") != "Gamma 2.2 Encoded AdobeRGB")
            throw std::runtime_error("Adobe buffer probe requires an Adobe RGB input");
        const auto to_adobe
            = ocio->getProcessor("Gamma 2.4 Encoded Rec.709", "Gamma 2.2 Encoded AdobeRGB")->getDefaultCPUProcessor();
        const auto from_adobe
            = ocio->getProcessor("Gamma 2.2 Encoded AdobeRGB", "Gamma 2.4 Encoded Rec.709")->getDefaultCPUProcessor();
        const auto document_output = [&](RGB rgb) {
            if (adobe_buffer) {
                to_adobe->applyRGB(rgb.data());
                for (float& channel : rgb)
                    channel = std::clamp(AdobeRGBTable::from_ocio(channel), 0.0f, 1.0f);
                from_adobe->applyRGB(rgb.data());
            }
            return rgb;
        };
        FilmPipeline::Settings settings;
        settings.resources_directory = resources;
        settings.negative_profile = config.at("negative");
        settings.print_profile = config.at("print");
        FilmPipeline base;
        if (!base.initialize(settings))
            throw std::runtime_error(base.error());
        Json report = {
            { "space", "Gamma 2.4 Encoded Rec.709; bounded display error metrics; float EXRs retain unclamped values" },
            { "adobe_rgbtable_buffer_probe", adobe_buffer },
            { "cases", Json::array() }
        };
        for (float ev : config.at("exposures").get<std::vector<float>>()) {
            if (!std::isfinite(ev) || std::abs(ev) > 16 || std::trunc(ev) != ev)
                throw std::runtime_error("Exposure must be a whole stop in the diagnostic range -16..16");
            settings.exposure_stops = ev;
            FilmPipeline baked;
            if (!baked.initialize(settings))
                throw std::runtime_error(baked.error());
            std::vector<RGB> reference(encoded.size()), equivalent(encoded.size());
            std::vector<Route> routes;
            for (const auto& item : config.at("routes")) {
                Route route;
                route.id = item.at("id");
                route.adobe_rgbtable = item.value("adobe_rgbtable", false);
                route.prophoto = item.value("prophoto_rgbtable", false);
                if (route.id.empty()
                    || route.id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-_") != std::string::npos)
                    throw std::runtime_error("Unsafe route ID");
                route.pre = ocio->getProcessor("ACES2065-1", route.prophoto
                                                                 ? "ACES2065-1"
                                                                 : item.at("input").get<std::string>().c_str())
                                ->getDefaultCPUProcessor();
                const auto file = OCIO::FileTransform::Create();
                file->setSrc(std::filesystem::absolute(item.at("file").get<std::string>()).string().c_str());
                file->setInterpolation(OCIO::INTERP_TETRAHEDRAL);
                route.table = ocio->getProcessor(file)->getDefaultCPUProcessor();
                route.inverse_pre = ocio->getProcessor(route.prophoto ? "ACES2065-1"
                                                                      : item.at("input").get<std::string>().c_str(),
                                                       "ACES2065-1")
                                        ->getDefaultCPUProcessor();
                if (item.contains("float_file")) {
                    const auto unquantized = OCIO::FileTransform::Create();
                    unquantized->setSrc(
                        std::filesystem::absolute(item.at("float_file").get<std::string>()).string().c_str());
                    unquantized->setInterpolation(OCIO::INTERP_TETRAHEDRAL);
                    route.float_table = ocio->getProcessor(unquantized)->getDefaultCPUProcessor();
                }
                route.post = ocio->getProcessor(route.prophoto ? "ACES2065-1"
                                                               : item.at("output").get<std::string>().c_str(),
                                                "Gamma 2.4 Encoded Rec.709")
                                 ->getDefaultCPUProcessor();
                route.pixels.resize(encoded.size());
                route.difference.resize(encoded.size());
                route.mask.resize(encoded.size());
                route.clipped_native.resize(encoded.size());
                routes.push_back(std::move(route));
            }
            Metric exposure, exposure_ap0;
            for (std::size_t i = 0; i < encoded.size(); ++i) {
                auto source = encoded[i];
                if (adobe_buffer)
                    for (float& channel : source)
                        channel = AdobeRGBTable::to_ocio(channel);
                const auto ap0 = transform.to_ap0(source);
                auto shifted = ap0;
                for (float& c : shifted)
                    c *= std::exp2(ev);
                const auto a = baked.process(ap0), b = base.process(shifted);
                if (!a.valid || !b.valid)
                    throw std::runtime_error("Invalid native render");
                reference[i] = document_output(a.rec709_gamma24);
                equivalent[i] = document_output(b.rec709_gamma24);
                exposure.add(reference[i], equivalent[i], false);
                exposure_ap0.add(a.ap0, b.ap0, false);
                for (auto& route : routes) {
                    auto rgb = shifted;
                    route.pre->applyRGB(rgb.data());
                    if (route.prophoto)
                        rgb = prophoto.from_ap0(rgb);
                    if (route.adobe_rgbtable)
                        for (float& channel : rgb)
                            channel = AdobeRGBTable::from_ocio(channel);
                    const bool inside = std::all_of(rgb.begin(), rgb.end(),
                                                    [](float c) { return std::isfinite(c) && c >= 0 && c <= 1; });
                    route.outside += !inside;
                    route.outside_numerical += !std::all_of(rgb.begin(), rgb.end(), [](float c) {
                        return std::isfinite(c) && c >= -1e-6f && c <= 1.0f + 1e-6f;
                    });
                    const RGB table_input = rgb;
                    for (float channel : table_input)
                        route.largest_domain_excursion
                            = std::max(route.largest_domain_excursion,
                                       std::max({ 0.0, -double(channel), double(channel) - 1.0 }));
                    RGB clipped_reference = reference[i];
                    if (!inside) {
                        auto clipped = table_input;
                        for (float& channel : clipped)
                            channel = std::clamp(channel, 0.0f, 1.0f);
                        if (route.adobe_rgbtable)
                            for (float& channel : clipped)
                                channel = AdobeRGBTable::to_ocio(channel);
                        if (route.prophoto)
                            clipped = prophoto.to_ap0(clipped);
                        route.inverse_pre->applyRGB(clipped.data());
                        const auto result = base.process(clipped);
                        if (!result.valid)
                            throw std::runtime_error("Invalid clipping-only reference");
                        clipped_reference = document_output(result.rec709_gamma24);
                    }
                    route.clipped_native[i] = clipped_reference;
                    route.clipping_only.add(reference[i], clipped_reference);
                    const auto finish = [&](RGB value) {
                        if (route.adobe_rgbtable)
                            for (float& channel : value)
                                channel = AdobeRGBTable::to_ocio(channel);
                        if (route.prophoto)
                            value = prophoto.to_ap0(value);
                        route.post->applyRGB(value.data());
                        return document_output(value);
                    };
                    route.table->applyRGB(rgb.data());
                    rgb = finish(rgb);
                    if (route.float_table) {
                        auto value = table_input;
                        route.float_table->applyRGB(value.data());
                        value = finish(value);
                        route.quantization_only.add(value, rgb);
                        route.interpolation_only.add(clipped_reference, value);
                    }
                    route.pixels[i] = rgb;
                    route.all.add(reference[i], rgb);
                    route.unbounded.add(reference[i], rgb, false);
                    if (inside)
                        route.inside.add(reference[i], rgb);
                    for (int c = 0; c < 3; ++c) {
                        route.difference[i][c] = std::abs(std::clamp(reference[i][c], 0.0f, 1.0f)
                                                          - std::clamp(rgb[c], 0.0f, 1.0f));
                        route.mask[i][c] = inside ? 1.0f : 0.0f;
                    }
                }
            }
            const auto prefix = "ev" + std::to_string(int(ev));
            write(directory / (prefix + "-native.exr"), reference, spec.width, spec.height);
            write(directory / (prefix + "-input-exposure.exr"), equivalent, spec.width, spec.height);
            Json result = { { "exposure_stops", ev },
                            { "native_input_vs_baked_exposure", exposure.json() },
                            { "native_input_vs_baked_exposure_ap0", exposure_ap0.json() },
                            { "routes", Json::object() } };
            for (const auto& route : routes) {
                write(directory / (prefix + "-" + route.id + ".exr"), route.pixels, spec.width, spec.height);
                write(directory / (prefix + "-" + route.id + "-difference.exr"), route.difference, spec.width,
                      spec.height);
                write(directory / (prefix + "-" + route.id + "-in-domain.exr"), route.mask, spec.width, spec.height);
                write(directory / (prefix + "-" + route.id + "-clipping-only.exr"), route.clipped_native, spec.width,
                      spec.height);
                result["routes"][route.id]
                    = { { "all_pixels", route.all.json() },
                        { "unbounded_output", route.unbounded.json() },
                        { "input_clipping_only", route.clipping_only.json() },
                        { "quantization_only", route.float_table ? route.quantization_only.json() : Json(nullptr) },
                        { "interpolation_only", route.float_table ? route.interpolation_only.json() : Json(nullptr) },
                        { "largest_encoded_domain_excursion", route.largest_domain_excursion },
                        { "in_domain", route.inside.json() },
                        { "outside_input_domain", route.outside },
                        { "outside_input_domain_1e_6", route.outside_numerical },
                        { "pixels", encoded.size() } };
            }
            report["cases"].push_back(result);
        }
        std::ofstream(directory / "report.json") << report.dump(2) << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
