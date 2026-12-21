// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#pragma once

/**
 * @file negative_basis_fixture.h
 * @brief Provides isolated profile-policy fixtures and direct-backend control samples.
 */
#include "colorimetry.h"
#include "inputtransform.h"
#include "profile_port_fixture.h"
#include "spectralreconstructor.h"

/**
 * @brief Review new stock packages in an isolated resource tree before promotion.
 */
struct DirectBackendTestOptions {
    std::string resources;
    bool diagnostic_gamuts = false;
    bool diagnostic_dense = false;
    bool valid = true;

    /**
     * @brief Parses resource selection and opt-in diagnostic sample flags for backend comparisons.
     */
    DirectBackendTestOptions(int argc, char** argv, const std::string& defaults)
        : resources(defaults)
    {
        for (int i = 1; i < argc; ++i) {
            const std::string option = argv[i];

            if (option == "--resources" && i + 1 < argc)
                resources = argv[++i];
            else if (option == "--diagnostic-negative-basis-gamuts")
                diagnostic_gamuts = diagnostic_dense = true;
            else if (option == "--diagnostic-negative-basis")
                diagnostic_dense = true;
            else
                valid = false;
        }

        if (resources.empty())
            valid = false;
    }
};

/**
 * @brief Reconstructs exposure-separated AP0 coefficients using lookup or optional refinement.
 */
inline std::array<float, 3>
negative_basis_reconstruction_coefficients(std::array<float, 3> input, const std::string& resources, bool optimized)
{
    static SpectralReconstructor model(resources + "/spectral/reconstruction/ACES2065_1.spec");
    const double y = Colorimetry::ap0_to_xyz_d60({ double(input[0]), double(input[1]), double(input[2]) }).y;

    if (y > .18) {
        const float scale = float(y / .18);
        for (auto& value : input)
            value /= scale;
    }

    const auto spectrum = model.reconstruct(input, optimized ? SpectralReconstructor::Method::Optimized
                                                             : SpectralReconstructor::Method::Lookup);

    return { spectrum.coeff[0], spectrum.coeff[1], spectrum.coeff[2] };
}

/**
 * @brief Returns the camera stocks used as controls by the negative-basis backend tests.
 */
inline std::vector<const char*>
negative_basis_stocks(bool include_5289 = false)
{
    std::vector<const char*> stocks = { "vision200t5274", "kodak-500t", "kodak-50d", "vision320t5277" };

    if (include_5289)
        stocks.push_back("vision800t5289");

    return stocks;
}

/**
 * @brief Isolated opt-in catalogue. Never write these experimental policies into resources.
 */
struct NegativeBasisFixture : ProfilePortFixture {
    /**
     * @brief Creates isolated negative-basis renderer policies without modifying shipped resources.
     */
    explicit NegativeBasisFixture(const std::filesystem::path& resources, bool include_5289 = false)
        : ProfilePortFixture(resources)
    {
        std::ifstream input(root / "profiles/renderer-policies.json");
        auto document = nlohmann::json::parse(input);

        auto& policies = document["policies"];

        int next = 0;

        for (const auto& p : policies)
            if (p.contains("zero_stop_log_exposure") || p.contains("exposure_coordinate"))
                next = std::max(next, p.at("selector_index").get<int>() + 1);

        for (const auto* stock : negative_basis_stocks(include_5289)) {
            auto found = std::find_if(policies.begin(), policies.end(),
                                      [&](const auto& p) { return p.at("stock") == stock; });

            if (found == policies.end()) {
                policies.push_back({ { "stock", stock },
                                     { "variant", "standard-negative" },
                                     { "identifier", stock },
                                     { "selector_index", next++ },
                                     { "exposure_coordinate", "relative_camera_stops" } });
                found = policies.end() - 1;
            }

            found->erase("negative_density_model");
            (*found)["diagnostic_only"] = true;
            (*found)["diagnostic_negative_dye_basis"] = true;
        }

        std::ofstream(root / "profiles/renderer-policies.json") << document.dump(2);
    }
};

/**
 * @brief Optional practical-gamut/HDR extension shared by both hardware harnesses.
 */
inline void
append_negative_basis_gamut_samples(std::vector<std::array<float, 3>>& samples, const std::string& resources)
{
    for (const char* name : { "Linear Rec.709 (sRGB)", "Linear Rec.2020" }) {
        InputTransform::Encoding encoding;

        if (!InputTransform::parse_encoding(name, encoding, resources))
            throw std::runtime_error(std::string("missing input transform: ") + name);

        const InputTransform transform(encoding, resources);

        for (int stop : { -4, 0, 4 })
            for (float r : { 0.0f, .125f, .25f, .5f, 1.0f })
                for (float g : { 0.0f, .125f, .25f, .5f, 1.0f })
                    for (float b : { 0.0f, .125f, .25f, .5f, 1.0f }) {
                        auto ap0 = transform.to_ap0({ r, g, b });

                        for (auto& value : ap0)
                            value *= std::exp2(float(stop));

                        samples.push_back(ap0);
                    }
    }
}

/**
 * @brief Returns the print selections exercised by the standard or expanded diagnostic set.
 */
inline std::vector<const char*>
negative_basis_prints(bool expanded)
{
    return expanded ? std::vector<const char*> { "none", "kodak-2383", "kodak-2393", "exrprint5386" }
                    : std::vector<const char*> { "none", "kodak-2383" };
}

/**
 * @brief Returns colour-separation trims exercised by the requested diagnostic set.
 */
inline std::vector<float>
negative_basis_trims(bool expanded)
{
    return expanded ? std::vector<float> { -4, 0 } : std::vector<float> { -4 };
}
