// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "compactfilmprofile.h"
#include "test_common.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>

namespace {
std::uint32_t
read_u32(const std::vector<char>& data, std::size_t offset)
{
    std::uint32_t value = 0;

    for (int i = 0; i < 4; ++i)
        value |= std::uint32_t(static_cast<unsigned char>(data[offset + i])) << (8 * i);

    return value;
}

void
write_u32(std::vector<char>& data, std::size_t offset, std::uint32_t value)
{
    for (int i = 0; i < 4; ++i)
        data[offset + i] = static_cast<char>(value >> (8 * i));
}
}  // namespace

// The fixture is emitted by the independent Python importer test. No resource
// checkout or source measurements are needed to exercise the runtime contract.
int
main(int argc, char** argv)
{
    if (argc != 2)
        return 1;

    CompactFilmProfile profile;
    bool passed = test::check(profile.load(argv[1]), "load Python-produced package: " + profile.error());

    if (!passed)
        return 1;

    passed &= test::check(profile.id() == "fixture-color" && profile.source_status() == "draft",
                          "identity and draft status");
    passed &= test::check(profile.series().size() == 2, "typed series count");

    const auto* characteristic = profile.find("standard-negative", "characteristic", "red");
    const auto* spectral = profile.find("standard-negative", "spectral", "blue");

    if (!characteristic || !spectral)
        return 1;

    passed &= test::check(characteristic->x.back() == 1.00000000001, "preserve native float64 coordinate");
    passed &= test::check(characteristic->y.front() < 0, "retain source overshoot");

    float value = 123.0f;

    passed &= test::check(!characteristic->sample(-2, value) && value == 123.0f, "no invented outside-domain values");
    passed &= test::check(characteristic->sample(0.5, value), "interior interpolation");
    passed &= test::near(value, 0.55, 1e-7, "linear stored-coordinate interpolation");
    passed &= test::check(!characteristic->sample(std::numeric_limits<double>::quiet_NaN(), value), "reject NaN query");

    CompactFilmProfile::Grid grid;

    passed &= test::check(spectral->resample(380, 700, 5, grid) && grid.values.size() == 65, "canonical spectral grid");
    passed &= test::check(grid.measured_support[0] == 0 && std::isnan(grid.values[0]) && grid.measured_support[4] == 1
                              && grid.measured_support.back() == 1,
                          "measured support mask");
    passed &= test::near(grid.values[34], 0.2, 1e-7, "grid interpolation retains log sensitivity");
    passed &= test::check(!spectral->resample(380, 700, 0, grid) && grid.values.empty(), "reject invalid grid");

    auto unspecified = *spectral;

    unspecified.interpolation = "unspecified";
    passed &= test::check(unspecified.sample(550, value) && !unspecified.sample(551, value),
                          "do not invent unspecified interpolation");
    passed &= test::check(profile.metadata_json().find("observations") != std::string::npos,
                          "retain scalar observations metadata");

    std::ifstream input(argv[1], std::ios::binary);
    const std::vector<char> good((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    const std::size_t directory = read_u32(good, 44), points = read_u32(good, 48);
    std::vector<std::vector<char>> bad;

    bad.push_back(good);
    bad.back().pop_back();
    bad.push_back(good);
    bad.back().push_back('x');

    for (const auto& change : std::vector<std::pair<std::size_t, std::uint32_t>> { { 8, 999 },
                                                                                   { 16, 1 },
                                                                                   { 20, 0xffffffff },
                                                                                   { 48, 0xffffffff },
                                                                                   { directory, 0xffffffff },
                                                                                   { directory + 68, 1 },
                                                                                   { directory + 72, 1 },
                                                                                   { points + 8, 0x7f800000 },
                                                                                   { points + 4, 0x7ff00000 } }) {
        bad.push_back(good);
        write_u32(bad.back(), change.first, change.second);
    }

    bad.push_back(good);

    for (std::size_t i = 0; i < 8; ++i)
        bad.back()[points + 12 + i] = bad.back()[points + i];

    const auto bad_path = std::filesystem::path(argv[1]).parent_path() / "corrupt.fvprofile";

    for (const auto& bytes : bad) {
        {
            std::ofstream output(bad_path, std::ios::binary);

            output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        }

        passed &= test::check(!profile.load(bad_path.string()) && !profile.valid() && profile.series().empty()
                                  && profile.id().empty() && !profile.error().empty(),
                              "reject corruption and clear previous state");
    }

    std::filesystem::remove(bad_path);

    return test::finish(passed, "compact profile reader");
}
