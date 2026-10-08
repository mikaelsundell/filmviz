// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell.

#include "negativeprofile.h"

#include <algorithm>

const std::vector<NegativeProfileCatalog::Profile>&
NegativeProfileCatalog::profiles()
{
    static const std::vector<Profile> supported
        = { { "verita-200d", "Kodak Verita 200D 5206/7206", "profiles/verita_200d", "kodak_verita_200d", -0.515f },
            { "kodak-50d", "Kodak Vision3 50D 5203/7203", "profiles/kodak_50d", "kodak_50d", -0.515f },
            { "exr-50d-5245", "Eastman EXR 50D 5245/7245", "profiles/exr_50d_5245",
              "eastman_exr_50d_5245", -0.7f },
            { "double-x-5222", "Eastman Double-X 5222/7222 (D-96 6.5 min)", "profiles/double_x_5222",
              "eastman_double_x_5222", -1.7f, true },
            { "double-x-5222-d96-9m", "Eastman Double-X 5222/7222 (D-96 9 min)", "profiles/double_x_5222",
              "eastman_double_x_5222", -1.7f, true, "eastman_double_x_5222_d96_9m_sensitometric_curves.csv" },
            { "double-x-5222-d96-4m", "Eastman Double-X 5222/7222 (D-96 4 min)", "profiles/double_x_5222",
              "eastman_double_x_5222", -1.7f, true, "eastman_double_x_5222_d96_4m_sensitometric_curves.csv" },
            { "double-x-5222-d96-5m", "Eastman Double-X 5222/7222 (D-96 5 min)", "profiles/double_x_5222",
              "eastman_double_x_5222", -1.7f, true, "eastman_double_x_5222_d96_5m_sensitometric_curves.csv" },
            { "double-x-5222-d96-12m", "Eastman Double-X 5222/7222 (D-96 12 min)", "profiles/double_x_5222",
              "eastman_double_x_5222", -1.7f, true, "eastman_double_x_5222_d96_12m_sensitometric_curves.csv" } };

    return supported;
}

const NegativeProfileCatalog::Profile*
NegativeProfileCatalog::find(const std::string& identifier)
{
    const auto& supported = profiles();
    const auto found = std::find_if(supported.begin(), supported.end(),
                                    [&](const Profile& profile) { return profile.identifier == identifier; });

    return found != supported.end() ? &*found : nullptr;
}

const NegativeProfileCatalog::Profile&
NegativeProfileCatalog::default_profile()
{
    return profiles().front();
}
