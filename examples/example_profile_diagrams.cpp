// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "diagramwriter.h"
#include "filmdyemodel.h"
#include "filmprocessor.h"
#include "filmstock.h"
#include "negativeprofile.h"
#include "printfilmstock.h"
#include "printprofile.h"
#include "spectralilluminant.h"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>

namespace {

std::string
resource_path(const std::filesystem::path& resources, const std::string& relative_path)
{
    return (resources / relative_path).string();
}

}  // namespace

int
main(int argc, const char* argv[])
{
    const std::filesystem::path resources = argc > 1 ? argv[1] : "resources";

    const std::filesystem::path output_directory = argc > 2 ? argv[2] : "profile_diagrams";

    std::error_code error;

    std::filesystem::create_directories(output_directory, error);

    if (error) {
        std::cerr << "Could not create output directory: " << output_directory << "\n";

        return EXIT_FAILURE;
    }

    const auto& negative_profile = NegativeProfileCatalog::default_profile();

    FilmStock negative(negative_profile.display_name);

    if (!negative.load_profile(resources.string(), negative_profile.identifier)) {
        std::cerr << "Could not load the " << negative_profile.display_name << " profile.\n";

        return EXIT_FAILURE;
    }

    SpectralIlluminant d60(SpectralIlluminant::Standard::D60);

    FilmProcessor::Settings negative_settings;

    FilmProcessor negative_processor(nullptr, negative, d60.curve(), negative_settings);

    FilmDyeModel negative_dye_model;

    if (!negative_dye_model.load_profile(resources.string(), negative_profile.identifier, negative,
                                         negative_settings.wavelength_min_nm, negative_settings.wavelength_max_nm,
                                         negative_settings.wavelength_step_nm,
                                         negative_profile.zero_stop_log_exposure)) {
        std::cerr << "Could not build the " << negative_profile.display_name << " dye model.\n";

        return EXIT_FAILURE;
    }

    const auto& print_profile = PrintProfileCatalog::default_profile();

    PrintFilmStock print(print_profile.display_name);

    if (!print.load_profile(resources.string(), print_profile.identifier)) {
        std::cerr << "Could not load the " << print_profile.display_name << " profile.\n";

        return EXIT_FAILURE;
    }

    bool success = true;

    success = DiagramWriter::write_film_diagnostics((output_directory / "verita_200d.png").string(), negative,
                                                    d60.curve(), negative_processor.settings(),
                                                    negative_processor.balance())
              && success;

    success = DiagramWriter::write_dye_model_diagnostics((output_directory / "verita_200d.png").string(), negative,
                                                         negative_dye_model)
              && success;

    success = DiagramWriter::write_print_stock_source_diagnostics((output_directory / "kodak_2383.png").string(), print)
              && success;

    if (!success) {
        std::cerr << "One or more profile diagrams could not be written.\n";

        return EXIT_FAILURE;
    }

    std::cout << "Wrote FilmViz profile diagrams to " << output_directory << "\n";

    return EXIT_SUCCESS;
}
