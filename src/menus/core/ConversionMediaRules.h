#pragma once
#include "menus/core/MenuRules.h"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fusionhud::menus {
    struct ConversionTheme {
        std::string id, music, background, logo;  // paths under Data; empty when the source install has none
    };
    struct ConversionCatalog {
        std::string defaultTheme;
        std::vector<ConversionTheme> themes;
        std::vector<std::string> loading;
    };

    // A member that is not the expected kind of file under Data reads as absent.
    inline std::string CatalogPath(const nlohmann::json& object, const char* key, std::string_view extension) {
        const auto found = object.find(key);
        if (found == object.end() || !found->is_string()) return {};
        const auto path = found->get<std::string>();
        return ValidDataPath(path, extension) ? path : std::string{};
    }

    // nullopt: not valid JSON. A theme with no id, or nothing usable, is dropped.
    inline std::optional<ConversionCatalog> ParseConversionCatalog(std::string_view text) {
        const auto data = nlohmann::json::parse(text, nullptr, false);
        if (!data.is_object()) return std::nullopt;
        ConversionCatalog catalog;
        if (const auto found = data.find("default"); found != data.end() && found->is_string()) catalog.defaultTheme = found->get<std::string>();
        for (const auto& row : data.value("themes", nlohmann::json::array())) {
            if (!row.is_object() || !row.contains("id") || !row["id"].is_string()) continue;
            ConversionTheme theme{row["id"].get<std::string>(), CatalogPath(row, "music", ".xwm"), CatalogPath(row, "background", ".dds"),
                                  CatalogPath(row, "logo", ".dds")};
            if (!theme.id.empty() && !(theme.music.empty() && theme.background.empty() && theme.logo.empty())) catalog.themes.push_back(std::move(theme));
        }
        for (const auto& row : data.value("loading", nlohmann::json::array()))
            if (row.is_string() && ValidDataPath(row.get<std::string>(), ".dds")) catalog.loading.push_back(row.get<std::string>());
        return catalog;
    }

    // `randomIndex` is any value; used modulo the theme count for "random". nullptr without themes. An empty or unknown
    // wanted id plays the catalog default, else the first theme.
    inline const ConversionTheme* ChooseConversionTheme(const ConversionCatalog& catalog, std::string_view wanted, std::size_t randomIndex) {
        if (catalog.themes.empty()) return nullptr;
        if (wanted == "random") return &catalog.themes[randomIndex % catalog.themes.size()];
        for (const auto id : {wanted, std::string_view{catalog.defaultTheme}})
            for (const auto& theme : catalog.themes)
                if (theme.id == id) return &theme;
        return &catalog.themes.front();
    }
}
