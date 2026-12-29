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

    nlohmann::json manifest, selectors;
    {
        std::ifstream catalog(fs::path(resources) / "profiles/native/catalog.json");
        std::ifstream policies(fs::path(resources) / "profiles/renderer-policies.json");

        catalog >> manifest;
        policies >> selectors;
    }

    passed &= test::check(inventory.size() == manifest.at("profiles").size(), "every installed stock discovered");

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

    passed &= test::check(ready == selectors.at("policies").size() && variants >= ready,
                          "every development listed; one renderable variant per stock selector");

    // Measurement/control conditions without characteristic curves are not listed as developments.
    passed &= test::check(!identifiers.count("double-x-5222@recommended_control")
                              && !identifiers.count("plus-x-5231@recommended_control")
                              && !identifiers.count("plus-x-reversal-7276@negative_processing"),
                          "measurement-only variants are not listed");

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
        auto& entries = policies["policies"];
        // The camera selector with the highest index can be removed without leaving a gap.
        auto removed = entries.end();

        for (auto p = entries.begin(); p != entries.end(); ++p)
            if (NegativeProfileCatalog::find(p->at("identifier").get<std::string>(), resources)
                && (removed == entries.end() || p->at("selector_index") > removed->at("selector_index")))
                removed = p;

        if (removed == entries.end())
            throw std::runtime_error("no camera selector");

        auto selector = *removed;
        const std::string stock = selector.at("stock"), variant = selector.at("variant");

        entries.erase(removed);
        write();

        const auto* initial = NegativeProfileCatalog::find(stock + "@" + variant, root);

        if (!initial)
            initial = NegativeProfileCatalog::find(stock, root);

        passed &= test::check(initial && !initial->renderable && !initial->reason.empty(),
                              "a stock variant without a selector is inspection only");

        selector["identifier"] = "fixture-camera";
        policies["policies"].push_back(selector);
        write();

        const auto* added = NegativeProfileCatalog::find("fixture-camera", root);

        passed &= test::check(added && added->renderable, "a new selector is discovered without C++ catalogue changes");
        passed &= test::check(NegativeProfileCatalog::find("fixture-camera", resources) == nullptr,
                              "resource roots remain isolated");

        policies["policies"].back()["variant"] = "not-a-variant";
        write();

        try {
            ProfileInventory::catalog(root);
            passed &= test::check(false, "a selector for a variant that cannot render is rejected");
        } catch (const std::exception&) {}

        fs::remove_all(temporary);
    } catch (const std::exception& error) {
        fs::remove_all(temporary);
        passed &= test::check(false, error.what());
    }

    return test::finish(passed, "dynamic profile inventory and stock selectors");
}
