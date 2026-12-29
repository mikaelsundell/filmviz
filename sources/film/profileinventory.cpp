// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "profileinventory.h"
#include "compactfilmprofile.h"
#include "displayorder.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <nlohmann/json.hpp>
#include <set>
#include <sstream>
#include <stdexcept>
#if defined(_WIN32)
#    include <windows.h>
#else
#    include <dlfcn.h>
#endif

bool
ProfileInventory::Stock::renderable() const
{
    return std::any_of(variants.begin(), variants.end(), [](const Variant& v) { return v.renderable; });
}

std::string
ProfileInventory::Stock::display_name() const
{
    return name;
}

std::string
ProfileInventory::Stock::reason() const
{
    return renderable()       ? "Renderer available; source approval is recorded separately."
           : variants.empty() ? "No declared process variants."
                              : variants.front().reason;
}

std::string
ProfileInventory::resource_directory(const std::string& resources)
{
    namespace fs = std::filesystem;

    if (!resources.empty())
        return fs::absolute(resources).lexically_normal().string();

    if (const char* root = std::getenv("FILMVIZ_RESOURCES"))
        if (*root)
            return fs::absolute(root).lexically_normal().string();

    fs::path binary;
#if defined(_WIN32)
    HMODULE module = nullptr;

    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCSTR>(&ProfileInventory::resource_directory), &module)) {
        char path[MAX_PATH] = {};

        if (GetModuleFileNameA(module, path, MAX_PATH))
            binary = path;
    }
#else
    Dl_info info {};

    if (dladdr(reinterpret_cast<const void*>(&ProfileInventory::resource_directory), &info) && info.dli_fname)
        binary = info.dli_fname;
#endif
    for (const auto& root : { binary.parent_path() / "resources", binary.parent_path().parent_path() / "bin/resources",
                              binary.parent_path().parent_path() / "Resources/filmviz", fs::path("resources"),
                              fs::path(FILMVIZ_SOURCE_RESOURCE_DIR) })
        if (fs::exists(root / "profiles/native/catalog.json"))
            return fs::absolute(root).lexically_normal().string();

    throw std::runtime_error("Filmviz native inventory not found; select a resource directory.");
}

std::string
ProfileInventory::revision(const std::string& resources)
{
    const auto root = resource_directory(resources);
    std::string key = root;

    for (const auto& file : { "profiles/native/catalog.json", "profiles/renderer-policies.json" }) {
        const auto path = std::filesystem::path(root) / file;

        key += ":"
               + std::to_string(
                   static_cast<long long>(std::filesystem::last_write_time(path).time_since_epoch().count()))
               + ":" + std::to_string(std::filesystem::file_size(path));
    }

    return key;
}

std::string
ProfileInventory::policy_fingerprint(const std::string& resources)
{
    std::ifstream input(std::filesystem::path(resource_directory(resources)) / "profiles/renderer-policies.json");

    return nlohmann::json::parse(input).dump();
}

const std::vector<ProfileInventory::Stock>&
ProfileInventory::catalog(const std::string& resources)
{
    static std::mutex mutex;
    static std::map<std::string, std::vector<Stock>> snapshots;
    const auto key = revision(resources);
    const std::lock_guard<std::mutex> guard(mutex);
    const auto cached = snapshots.find(key);

    if (cached != snapshots.end())
        return cached->second;

    const auto root = resource_directory(resources);
    std::ifstream policy_input(std::filesystem::path(root) / "profiles/renderer-policies.json");
    const auto policy_document = nlohmann::json::parse(policy_input);

    if (policy_document.at("version") != 1)
        throw std::runtime_error("Unsupported renderer policy version");

    const auto& policies = policy_document.at("policies");
    std::set<std::string> used_policies, identifiers, selector_indices;
    const auto directory = std::filesystem::path(root) / "profiles/native";
    std::ifstream input(directory / "catalog.json");

    if (!input)
        throw std::runtime_error("Native profile inventory not found: " + directory.string());

    const auto catalog = nlohmann::json::parse(input);

    std::vector<Stock> result;

    for (const auto& entry : catalog.at("profiles")) {
        Stock stock;

        stock.asset = entry.at("asset");

        const std::filesystem::path asset_path(stock.asset);

        if (asset_path.filename() != asset_path || asset_path.extension() != ".fvprofile")
            throw std::runtime_error("Invalid inventory asset filename");

        CompactFilmProfile asset;

        if (!asset.load((directory / asset_path).string()))
            throw std::runtime_error(asset.error());

        stock.id = asset.id();
        stock.name = asset.name();
        stock.function = asset.function();
        stock.image_type = asset.image_type();
        stock.source_status = asset.source_status();

        if (entry.at("id") != stock.id || entry.at("function") != stock.function
            || entry.at("image_type") != stock.image_type || entry.at("source_status") != stock.source_status)
            throw std::runtime_error("Native inventory identity mismatch: " + stock.asset);

        const auto metadata = nlohmann::json::parse(asset.metadata_json());

        for (const auto& source_variant : metadata.at("variants")) {
            Variant variant;

            variant.id = source_variant.at("id");
            variant.identifier = stock.variants.empty() && metadata.at("variants").size() == 1
                                     ? stock.id
                                     : stock.id + "@" + variant.id;

            variant.label = source_variant.value("process", variant.id);

            if (source_variant.contains("development_minutes")) {
                std::ostringstream label;

                label << variant.label.substr(0, variant.label.find(' ')) << " "
                      << source_variant.at("development_minutes").get<double>() << " min";

                variant.label = label.str();
            }

            bool characteristic = false;

            for (const auto& group : metadata.at("measurement_groups"))
                characteristic |= group.at("variant") == variant.id && group.at("kind") == "characteristic"
                                  && group.at("availability") == "available" && !group.at("series").empty();

            // Measurement/control conditions without characteristic curves are not developments:
            // they stay in the package, where other developments read their sensitivity, MTF and
            // grain, but are not listed or selectable.
            if (!characteristic)
                continue;

            const bool candidate = source_variant.at("process_type") == stock.function;

            for (const auto& policy : policies) {
                if (policy.at("stock") != stock.id || policy.at("variant") != variant.id)
                    continue;

                const auto policy_key = stock.id + "@" + variant.id;

                if (!used_policies.insert(policy_key).second)
                    throw std::runtime_error("Duplicate stock selector: " + policy_key);
                if (!candidate)
                    throw std::runtime_error("Stock selector names a variant that cannot be rendered: " + policy_key);

                variant.identifier = policy.at("identifier");

                if (variant.identifier.empty())
                    throw std::runtime_error("Renderer identifier must not be empty");

                variant.selector_index = policy.at("selector_index");

                if (variant.selector_index < 0
                    || !selector_indices
                            .insert((stock.function == "print" ? std::string("print") : std::string("camera")) + ":"
                                    + std::to_string(variant.selector_index))
                            .second)
                    throw std::runtime_error("Duplicate/negative renderer selector index");

                // Every stock is prepared by the same rules for its function and image type.
                auto& selection = variant.selection;
                selection.file = (directory / stock.asset).string();
                selection.variant = variant.id;
                selection.color_reversal = stock.function == "reversal" && stock.image_type == "color";
                selection.monochrome_reversal = stock.function == "reversal" && stock.image_type == "monochrome";

                // Test-only switch: the diagnostic total-density dye basis, in an isolated resource copy.
                const bool diagnostic = policy.value("diagnostic_negative_dye_basis", false);

                if (diagnostic && !policy.value("diagnostic_only", false))
                    throw std::runtime_error("Diagnostic negative dye basis requires diagnostic_only: " + policy_key);

                selection.own_dye_total_density = diagnostic;
                variant.exposure_reference = stock.function == "print" ? "print_grey_aim" : "middle_grey";

                CompactProfileAdapter::Data prepared;
                std::string error;

                if (!CompactProfileAdapter::prepare(selection,
                                                    stock.function == "print" ? CompactProfileAdapter::Stage::Print
                                                                              : CompactProfileAdapter::Stage::Negative,
                                                    380, 700, 5, prepared, error))
                    throw std::runtime_error("Cannot prepare " + policy_key + ": " + error);

                if (stock.function != "print") {
                    // The diagnostic basis uses no measured references, so it places middle grey at the
                    // published exposure origin.
                    variant.zero_stop_log_exposure
                        = diagnostic ? 0.f : static_cast<float>(prepared.middle_grey_log_exposure);

                    if (!std::isfinite(variant.zero_stop_log_exposure))
                        throw std::runtime_error("No middle-grey exposure for " + policy_key);
                }

                variant.mtf_available = std::all_of(prepared.mtf.begin(), prepared.mtf.end(),
                                                    [](const auto& c) { return c.valid_knots(); });
                variant.grain_available = prepared.grain.density[0].valid_knots()
                                          && prepared.grain.sigma[0].valid_knots();
                variant.renderable = true;
            }

            if (!identifiers.insert(variant.identifier).second)
                throw std::runtime_error("Duplicate inventory selector identifier");

            if (!variant.renderable)
                variant.reason = !candidate ? "This variant's process differs from the stock's own; it is not rendered."
                                            : "No stock selector assigned in renderer-policies.json.";

            stock.variants.push_back(std::move(variant));
        }

        result.push_back(std::move(stock));
    }

    for (const auto& function : { std::string("negative"), std::string("print") }) {
        std::set<int> indices;

        for (const auto& stock : result)
            if ((stock.function == "print" ? "print" : "negative") == function)
                for (const auto& variant : stock.variants)
                    if (variant.renderable)
                        indices.insert(variant.selector_index);

        int expected = 0;

        for (int index : indices)
            if (index != expected++)
                throw std::runtime_error("Renderer selector indices must remain contiguous; preserve saved OFX slots");
    }

    if (used_policies.size() != policies.size())
        throw std::runtime_error("Renderer policy references an absent stock/variant");

    return snapshots.emplace(key, std::move(result)).first->second;
}

std::vector<ProfileInventory::Stock>
ProfileInventory::stocks(const std::string& resources, bool printing)
{
    auto inventory = load(resources);

    inventory.erase(std::remove_if(inventory.begin(), inventory.end(),
                                   [&](const Stock& s) {
                                       return printing ? s.function != "print" : s.function == "print";
                                   }),
                    inventory.end());

    for (auto& stock : inventory)
        std::stable_sort(stock.variants.begin(), stock.variants.end(),
                         [](const Variant& a, const Variant& b) { return DisplayOrder::less(a.label, b.label); });

    // Only the derived stock selector is alphabetical. The canonical profile
    // vectors and selector_index values remain authoritative for saved projects.
    std::stable_sort(inventory.begin(), inventory.end(), [](const Stock& a, const Stock& b) {
        return DisplayOrder::less(a.display_name(), b.display_name());
    });

    return inventory;
}

CompactProfileSelection
ProfileInventory::selection(const std::string& resources, const std::string& identifier, bool printing)
{
    for (const auto& stock : catalog(resources))
        for (const auto& variant : stock.variants)
            if (variant.identifier == identifier
                || (identifier.empty() && variant.selector_index == 0 && printing == (stock.function == "print"))) {
                if (!variant.renderable)
                    throw std::runtime_error(stock.name + ": " + variant.reason);

                if (printing != (stock.function == "print"))
                    throw std::runtime_error("Stock is incompatible with this pipeline stage");

                return variant.selection;
            }

    throw std::runtime_error("Unknown inventory profile: " + identifier);
}
