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
    const bool approximate = std::any_of(variants.begin(), variants.end(),
                                         [](const Variant& v) { return v.approximate; });

    return name + (approximate ? " [Approximate]" : "");
}

std::string
ProfileInventory::Stock::reason() const
{
    for (const auto& variant : variants)
        if (variant.renderable && variant.approximate)
            return variant.reason;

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

    throw std::runtime_error("FilmViz native inventory not found; select a resource directory.");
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

    const auto audit = std::filesystem::path(root) / "profiles/rendering-audit.json";

    if (std::filesystem::exists(audit))
        key += ":audit:"
               + std::to_string(
                   static_cast<long long>(std::filesystem::last_write_time(audit).time_since_epoch().count()));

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

    nlohmann::json audit;
    {
        std::ifstream input(std::filesystem::path(root) / "profiles/rendering-audit.json");

        if (input)
            audit = nlohmann::json::parse(input);
    }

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

            for (const auto& policy : policies) {
                if (policy.at("stock") != stock.id || policy.at("variant") != variant.id)
                    continue;

                const auto policy_key = stock.id + "@" + variant.id;

                if (!used_policies.insert(policy_key).second)
                    throw std::runtime_error("Duplicate renderer policy: " + policy_key);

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

                auto& selection = variant.selection;
                selection.file = (directory / stock.asset).string();
                selection.variant = variant.id;
                selection.allow_draft = policy_document.at("defaults").value("allow_draft", false);
                selection.preserve_native_density_support
                    = policy_document.at("defaults").value("preserve_native_density_support", false);

                if (policy.contains("print_density_amplitudes"))
                    selection.print_density_amplitudes
                        = policy.at("print_density_amplitudes").get<std::array<double, 3>>();

                selection.print_status_a_coordinates = policy.value("print_coordinate_model", "")
                                                       == "native_status_a_fixed_basis";
                selection.color_reversal = policy.value("camera_process", "negative") == "color_reversal";
                selection.monochrome_reversal = policy.value("camera_process", "negative") == "monochrome_reversal";
                variant.exposure_reference = policy.value("exposure_coordinate", "source_log_exposure_anchor");
                selection.source_log_exposure_per_coordinate = policy.value("source_log_exposure_per_coordinate",
                                                                            std::numeric_limits<double>::quiet_NaN());
                selection.source_exposure_coordinate_origin = policy.value("source_exposure_coordinate_origin", 0.0);
                selection.source_midscale_reference = variant.exposure_reference == "source_midscale_reference";
                selection.source_defined_reversal_dyes = policy.value("reversal_dye_basis", "")
                                                         == "source_defined_density";
                selection.characteristic_group = policy.value("characteristic_group", "");

                const auto density_model = policy.value("negative_density_model", std::string());

                if (!density_model.empty() && density_model != "own_cmy_total_density")
                    throw std::runtime_error("Unsupported negative density model: " + density_model);

                const bool diagnostic = policy.value("diagnostic_negative_dye_basis", false);

                if (diagnostic && !policy.value("diagnostic_only", false))
                    throw std::runtime_error("Experimental negative basis requires diagnostic_only policy");

                variant.approximate = density_model == "own_cmy_total_density";
                selection.own_dye_total_density = variant.approximate || diagnostic;
                selection.requires_print = variant.approximate;

                if (variant.approximate) {
                    variant.reason = policy.at("approximation");

                    if (variant.reason.empty() || policy.value("evidence", std::string()).empty())
                        throw std::runtime_error("Approximation requires documented evidence and limitations");
                }

                if (variant.exposure_reference == "native_density_reference")
                    selection.monochrome_reference_density = policy.at("monochrome_reference_density");

                const bool derived_origin = variant.exposure_reference == "native_density_reference"
                                            || variant.exposure_reference == "reversal_source_neutral_green";

                selection.reversal_source_neutral_reference = variant.exposure_reference
                                                              == "reversal_source_neutral_green";
                selection.relative_camera_stops = policy.value("exposure_coordinate", "absolute_log_exposure")
                                                  == "relative_camera_stops";
                selection.allow_relative_sensitivity = policy.value("allow_relative_sensitivity", false);
                selection.monochrome_reference_variant = policy.value("monochrome_reference_variant", "");
                selection.sensitivity_variant = policy.value("sensitivity_variant", "");
                selection.sensitivity_role = policy.value("sensitivity_role", "");
                selection.effects_variant = policy.value("effects_variant", "");
                selection.granularity_variant = policy.value("granularity_variant", "");
                selection.stop_zero_log_exposure = policy.value("stop_zero_log_exposure",
                                                                std::numeric_limits<double>::quiet_NaN());
                selection.log_exposure_per_stop = policy.value("log_exposure_per_stop",
                                                               std::numeric_limits<double>::quiet_NaN());

                if (stock.function != "print") {
                    if (selection.relative_camera_stops || selection.source_midscale_reference) {
                        if (policy.contains("zero_stop_log_exposure"))
                            throw std::runtime_error("Relative stop origin is not an absolute exposure anchor");

                        variant.zero_stop_log_exposure = 0;
                    }
                    else if (!derived_origin)
                        variant.zero_stop_log_exposure = policy.at("zero_stop_log_exposure");

                    if (derived_origin && policy.contains("zero_stop_log_exposure"))
                        throw std::runtime_error(
                            "Source-derived preview reference must not contain a borrowed exposure anchor");

                    if (!derived_origin && !std::isfinite(variant.zero_stop_log_exposure))
                        throw std::runtime_error("Invalid exposure anchor");
                }

                CompactProfileAdapter::Data prepared;
                std::string error;

                if (stock.function != "negative" && stock.function != "print" && !selection.monochrome_reversal
                    && !selection.color_reversal)
                    throw std::runtime_error("Renderer policy requires a supported stock function");

                if (!CompactProfileAdapter::prepare(selection,
                                                    stock.function == "print" ? CompactProfileAdapter::Stage::Print
                                                                              : CompactProfileAdapter::Stage::Negative,
                                                    380, 700, 5, prepared, error))
                    throw std::runtime_error("Invalid renderer policy for " + policy_key + ": " + error);

                variant.mtf_available = std::all_of(prepared.mtf.begin(), prepared.mtf.end(),
                                                    [](const auto& c) { return c.valid_knots(); });

                if (derived_origin) {
                    variant.zero_stop_log_exposure = selection.reversal_source_neutral_reference
                                                         ? prepared.reversal_reference_log_exposure
                                                         : prepared.monochrome_reference_log_exposure;

                    if (!std::isfinite(variant.zero_stop_log_exposure))
                        throw std::runtime_error("Invalid source-derived preview origin");
                }

                variant.grain_available = prepared.grain.density[0].valid_knots()
                                          && prepared.grain.sigma[0].valid_knots();
                variant.renderable = true;
            }

            if (!identifiers.insert(variant.identifier).second)
                throw std::runtime_error("Duplicate inventory selector identifier");

            if (!variant.renderable) {
                if (stock.function == "reversal" || source_variant.at("process_type") != stock.function)
                    variant.reason
                        = "This process variant needs its own source-verified renderer policy; available reversal engines do not establish its exposure or spectral model.";
                else if (stock.function == "print" && stock.image_type == "color")
                    variant.reason = "Stock-specific print dye amplitudes and calibration are not configured.";
                else {
                    bool characteristic = false, unresolved_axis = false;

                    for (const auto& group : metadata.at("measurement_groups")) {
                        if (group.at("variant") != variant.id || group.at("kind") != "characteristic")
                            continue;

                        for (const auto& series : group.at("series")) {
                            characteristic = true;

                            const auto& x = series.at("x");

                            if (x.at("quantity") != "log10_exposure" && !x.contains("mapping"))
                                unresolved_axis = true;
                        }
                    }

                    variant.reason
                        = !characteristic ? "No characteristic curves in this measurement/control variant."
                          : unresolved_axis
                              ? "Exposure-axis mapping and stock renderer policy are not configured."
                              : "Stock renderer policy, including the zero-stop exposure anchor, is not configured.";
                }
            }

            if (!variant.renderable && audit.is_object()
                && audit.value("source_revision", "") == catalog.value("source_revision", "")) {
                for (const auto& reviewed : audit.at("stocks")) {
                    if (reviewed.at("id") != stock.id || reviewed.at("asset_sha256") != entry.at("asset_sha256"))
                        continue;
                    for (const auto& v : reviewed.at("variants"))
                        if (v.at("id") == variant.id && !v.at("blockers").empty()) {
                            variant.reason.clear();

                            for (const auto& b : v.at("blockers")) {
                                if (!variant.reason.empty())
                                    variant.reason += " ";

                                variant.reason += b.at("message").get<std::string>();
                            }
                        }
                }
            }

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
