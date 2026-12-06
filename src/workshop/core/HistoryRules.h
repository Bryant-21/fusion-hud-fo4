#pragma once

#include "workshop/core/PieceRules.h"
#include <nlohmann/json.hpp>
#include <optional>

namespace fusionhud::workshop::modify {
struct BuildHistory {
    RecentRecipes recent;
    RecipeFilter filter{RecipeFilter::All};
};

inline nlohmann::json EncodeHistory(const BuildHistory& history)
{
    nlohmann::json entries = nlohmann::json::array();
    const auto key = [](const FormKey& form) { return nlohmann::json{{"plugin", form.plugin}, {"object", form.object}}; };
    for (const auto& entry : history.recent.entries) entries.push_back({{"recipe", key(entry.recipe)}, {"object", key(entry.object)},
        {"keyword", key(entry.keyword)}, {"variantGroup", key(entry.variantGroup)}, {"variant", entry.variant}});
    return {{"filter", static_cast<unsigned>(history.filter)}, {"entries", entries}};
}

inline std::optional<BuildHistory> DecodeHistory(const nlohmann::json& source)
{
    const auto integer = [](const nlohmann::json& value, std::uint32_t max) {
        return value.is_number_integer() && value >= 0 && value <= max;
    };
    if (!source.is_object() || !source.contains("filter") || !integer(source["filter"], 4) || !source.contains("entries") || !source["entries"].is_array() || source["entries"].size() > 20) return {};
    BuildHistory history;
    history.filter = static_cast<RecipeFilter>(source["filter"].get<unsigned>());
    const auto key = [&](const nlohmann::json& value, FormKey& form) {
        if (!value.is_object() || !value.contains("plugin") || !value["plugin"].is_string() ||
            !value.contains("object") || !integer(value["object"], 0xFFFFFF)) return false;
        form = {value["plugin"].get<std::string>(), value["object"].get<std::uint32_t>()};
        return form.plugin.size() <= 260 && form.plugin.find_first_of("/\\\0", 0, 3) == std::string::npos &&
            (form.plugin.empty() == (form.object == 0));
    };
    for (const auto& value : source["entries"]) {
        if (!value.is_object() || !value.contains("variant") || !integer(value["variant"], UINT32_MAX)) return {};
        CatalogEntry entry;
        for (const auto& [name, form] : {std::pair{"recipe", &entry.recipe}, {"object", &entry.object},
                 {"keyword", &entry.keyword}, {"variantGroup", &entry.variantGroup}})
            if (!value.contains(name) || !key(value[name], *form)) return {};
        entry.variant = value["variant"].get<std::uint32_t>();
        if (entry.recipe.plugin.empty() || std::ranges::any_of(history.recent.entries,
                [&](const auto& old) { return old.SameRecipe(entry); })) return {};
        history.recent.entries.push_back(std::move(entry));
    }
    return history;
}
}
