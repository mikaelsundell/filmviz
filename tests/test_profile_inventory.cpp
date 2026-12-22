// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "displayorder.h"
#include "negativeprofile.h"
#include "printprofile.h"
#include "profileinventory.h"
#include "test_common.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <set>

int
main()
{
    namespace fs = std::filesystem;

    bool passed = true;
    const std::string resources = FILMVIZ_TEST_RESOURCE_DIR;
    const auto& inventory = ProfileInventory::catalog(resources);

    passed &= test::check(inventory.size() == 44, "all 44 imported stocks discovered");

    std::set<std::string> identifiers;
    std::size_t variants = 0, ready = 0;

    for (const auto& stock : inventory)
        for (const auto& variant : stock.variants) {
            ++variants;
            ready += variant.renderable;
            passed &= test::check(identifiers.insert(variant.identifier).second, "inventory identifiers unique");

            if (!variant.renderable) {
                passed &= test::check(!variant.reason.empty(), "missing renderer policy/process reason visible");

                try {
                    ProfileInventory::selection(resources, variant.identifier, stock.function == "print");
                    passed &= test::check(false, "unsupported stock must not render through a substituted policy");
                } catch (const std::exception&) {}
            }
        }

    passed &= test::check(variants == 57 && ready == 54,
                          "all variants visible, source inventory distinct from render readiness");

    for (bool printing : { false, true }) {
        const auto display = ProfileInventory::stocks(resources, printing);
        passed &= test::check(std::is_sorted(display.begin(), display.end(),
                                             [](const auto& a, const auto& b) {
                                                 return DisplayOrder::less(a.display_name(), b.display_name());
                                             }),
                              "stock selectors use alphabetical presentation order");
        for (const auto& stock : display)
            passed &= test::check(std::is_sorted(stock.variants.begin(), stock.variants.end(),
                                                 [](const auto& a, const auto& b) {
                                                     return DisplayOrder::less(a.label, b.label);
                                                 }),
                                  "development labels use alphabetical presentation order");
    }

    const char* old_negative[] = { "verita-200d",          "kodak-50d",
                                   "exr-50d-5245",         "double-x-5222",
                                   "double-x-5222-d96-9m", "double-x-5222-d96-4m",
                                   "double-x-5222-d96-5m", "double-x-5222-d96-12m" };

    const auto& negatives = NegativeProfileCatalog::profiles(resources);

    for (std::size_t i = 0; i < 8; ++i)
        passed &= test::check(negatives[i].identifier == old_negative[i], "saved OFX negative indices preserved");

    const auto temporary = fs::temp_directory_path()
                           / ("filmviz-inventory-"
                              + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));

    try {
        fs::create_directories(temporary / "profiles");
        fs::copy(fs::path(resources) / "profiles/native", temporary / "profiles/native", fs::copy_options::recursive);
        fs::copy_file(fs::path(resources) / "profiles/renderer-policies.json",
                      temporary / "profiles/renderer-policies.json");

        const auto policies_path = temporary / "profiles/renderer-policies.json";
        std::ifstream input(policies_path);
        auto policies = nlohmann::json::parse(input);

        input.close();

        const auto write = [&] {
            std::ofstream output(policies_path);

            output << policies.dump(2);
            output.close();
            fs::last_write_time(policies_path, fs::file_time_type::clock::now() + std::chrono::seconds(2));
        };

        const auto root = temporary.string();
        // Isolate policy discovery even after this stock gains a production policy.
        auto& entries = policies["policies"];
        entries.erase(std::remove_if(entries.begin(), entries.end(),
                                     [](const auto& p) { return p.at("stock") == "plus-x-5231"; }),
                      entries.end());
        // Compact only this isolated fixture's camera slots after removing policies.
        int temporary_camera_index = 0;

        for (auto& p : entries)
            if (p.contains("zero_stop_log_exposure") || p.contains("exposure_coordinate"))
                p["selector_index"] = temporary_camera_index++;

        write();

        const auto* initial = NegativeProfileCatalog::find("plus-x-5231@d96-4m", root);

        passed &= test::check(initial && !initial->renderable, "stock without a policy is inspection only");

        int fixture_index = 0;

        for (const auto& p : entries)
            if (p.contains("zero_stop_log_exposure") || p.contains("exposure_coordinate"))
                fixture_index = std::max(fixture_index, p.at("selector_index").get<int>() + 1);
        // Test-only anchor: demonstrates policy discovery, not a physical calibration claim.
        policies["policies"].push_back({ { "stock", "plus-x-5231" },
                                         { "variant", "d96-4m" },
                                         { "identifier", "fixture-plus-x" },
                                         { "selector_index", fixture_index },
                                         { "sensitivity_variant", "recommended_control" },
                                         { "sensitivity_role", "sensitivity_dmin_0p3" },
                                         { "effects_variant", "recommended_control" },
                                         { "granularity_variant", "recommended_control" },
                                         { "zero_stop_log_exposure", -1.5 } });

        write();

        const auto* added = NegativeProfileCatalog::find("fixture-plus-x", root);

        passed &= test::check(added && added->renderable && added->asset == "plus-x-5231.fvprofile",
                              "new explicit policy discovered without C++ catalogue changes");
        passed &= test::check(NegativeProfileCatalog::find("fixture-plus-x", resources) == nullptr,
                              "resource roots remain isolated");
        policies["policies"].back().erase("zero_stop_log_exposure");
        write();

        try {
            ProfileInventory::catalog(root);
            passed &= test::check(false, "invalid calibration policy rejected");
        } catch (const std::exception&) {}

        fs::remove_all(temporary);
    } catch (const std::exception& error) {
        fs::remove_all(temporary);
        passed &= test::check(false, error.what());
    }

    return test::finish(passed, "dynamic profile inventory and renderer policies");
}
