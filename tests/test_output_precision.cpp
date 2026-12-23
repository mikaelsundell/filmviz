// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "filmpipeline.h"
#include "imageprocessor.h"
#include "inputtransform.h"
#include "test_common.h"

#include <OpenImageIO/imagebuf.h>
#include <OpenImageIO/imageio.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

using namespace OIIO;

namespace {

bool
render(const std::string& input, const std::string& output, const std::string& print, ImageProcessor::Output encoding,
       float exposure, float mtf)
{
    FilmPipeline pipeline;
    FilmPipeline::Settings pipeline_settings;

    pipeline_settings.resources_directory = FILMVIZ_TEST_RESOURCE_DIR;
    pipeline_settings.negative_profile = "kodak-250d";
    pipeline_settings.print_profile = print;
    pipeline_settings.exposure_stops = exposure;

    if (!pipeline.initialize(pipeline_settings))
        return false;

    ImageProcessor::Settings settings;

    settings.use_lut_acceleration = false;
    settings.output = encoding;
    settings.negative_mtf_amount = mtf;
    settings.print_mtf_amount = mtf;

    const InputTransform transform(InputTransform::Encoding::ACES2065_1_Linear, FILMVIZ_TEST_RESOURCE_DIR);

    ImageProcessor processor;

    return processor.process(input, output, pipeline, transform, settings);
}

TypeDesc
file_type(const std::string& filename)
{
    auto file = ImageInput::open(filename);

    return file ? file->spec().format : TypeDesc::UNKNOWN;
}

float
file_maximum(const std::string& filename)
{
    ImageBuf image(filename);
    std::vector<float> pixels(static_cast<std::size_t>(image.spec().width * image.spec().height * 3));

    image.get_pixels(ROI(0, image.spec().width, 0, image.spec().height, 0, 1, 0, 3), TypeDesc::FLOAT, pixels.data());

    return pixels.empty() ? 0.0f : *std::max_element(pixels.begin(), pixels.end());
}

}  // namespace

int
main()
{
    const std::filesystem::path directory = std::filesystem::temp_directory_path() / "filmviz_output_precision";

    std::filesystem::create_directories(directory);

    // A small AP0 ramp from deep shadow to a bright highlight, with a hard edge for the MTF.
    const int width = 16, height = 4;
    std::vector<float> input(static_cast<std::size_t>(width * height * 3));

    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            for (int c = 0; c < 3; ++c)
                input[static_cast<std::size_t>((y * width + x) * 3 + c)] = x < width / 2 ? 0.002f * float(x + 1)
                                                                                           : 4.0f;

    const std::string input_name = (directory / "input.exr").string();

    {
        ImageSpec spec(width, height, 3, TypeDesc::FLOAT);
        ImageBuf image(spec, input.data());

        if (!image.write(input_name))
            return test::finish(test::check(false, "writes the synthetic input"), "output precision");
    }

    bool passed = true;

    const std::string exr = (directory / "ap0.exr").string();
    const std::string tif = (directory / "ap0.tif").string();
    const std::string png = (directory / "ap0.png").string();
    const std::string display = (directory / "rec709.tif").string();

    passed &= test::check(render(input_name, exr, "none", ImageProcessor::Output::AP0Linear, 2.0f, 1.0f),
                          "renders linear AP0 to OpenEXR");
    passed &= test::check(render(input_name, tif, "none", ImageProcessor::Output::AP0Linear, 2.0f, 1.0f),
                          "renders linear AP0 to TIFF");
    passed &= test::check(render(input_name, png, "none", ImageProcessor::Output::AP0Linear, 2.0f, 1.0f),
                          "renders linear AP0 to PNG");
    passed &= test::check(render(input_name, display, "kodak-2383", ImageProcessor::Output::Rec709Gamma24, 0.0f, 1.0f),
                          "renders Rec.709 Gamma 2.4 to TIFF");

    if (!passed)
        return test::finish(false, "output precision");

    // Linear AP0 is floating point where the format holds it.
    passed &= test::check(file_type(exr) == TypeDesc::HALF, "linear AP0 OpenEXR is half float");
    passed &= test::check(file_type(tif) == TypeDesc::FLOAT, "linear AP0 TIFF is 32-bit float");
    passed &= test::check(file_type(png) == TypeDesc::UINT16, "linear AP0 PNG falls back to 16-bit");
    passed &= test::check(file_type(display) == TypeDesc::UINT16, "display-encoded TIFF stays 16-bit");

    // The pipeline does not clamp: an unprinted negative keeps scene values above 1
    // through the MTF filter, and only the integer file is limited to its code range.
    passed &= test::check(file_maximum(exr) > 1.0f, "linear AP0 OpenEXR keeps values above 1");
    passed &= test::check(file_maximum(tif) > 1.0f, "linear AP0 TIFF keeps values above 1");
    passed &= test::check(file_maximum(png) <= 1.0f, "integer output is limited to its code range");

    std::filesystem::remove_all(directory);

    return test::finish(passed, "output precision");
}
