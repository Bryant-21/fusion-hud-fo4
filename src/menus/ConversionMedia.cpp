#include "pch.h"
#include "menus/ConversionMedia.h"

#include "fusionframework/Paths.h"
#include "hud/Settings.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>

namespace fusionhud::menus {
    namespace {
        // The first default wins; asset paths in a catalog are relative to Data, not to its folder.
        ConversionCatalog ReadCatalogs() {
            ConversionCatalog merged;
            std::error_code error;
            std::vector<std::filesystem::path> files;
            for (const auto& companion : std::filesystem::directory_iterator(fusionframework::paths::GameRoot() / "Data/F4SE/Plugins", error)) {
                std::error_code mediaError;
                for (const auto& theme : std::filesystem::directory_iterator(companion.path() / "menu-media", mediaError))
                    if (auto file = theme.path() / "catalog.json"; std::filesystem::is_regular_file(file, mediaError)) files.push_back(std::move(file));
            }
            std::ranges::sort(files);
            for (const auto& file : files) {
                std::ifstream stream(file, std::ios::binary);
                const std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
                auto catalog = ParseConversionCatalog(text);
                if (!catalog) {
                    spdlog::warn("main menu: invalid conversion media catalog {}", file.string());
                    continue;
                }
                spdlog::info("main menu: {} conversion themes, {} loading screens from {}", catalog->themes.size(), catalog->loading.size(), file.string());
                if (merged.defaultTheme.empty()) merged.defaultTheme = catalog->defaultTheme;
                std::ranges::move(catalog->themes, std::back_inserter(merged.themes));
                std::ranges::move(catalog->loading, std::back_inserter(merged.loading));
            }
            return merged;
        }

        // Read once: the title menu and every loading screen ask; the folder does not change while the game runs.
        const ConversionCatalog& Catalog() {
            static const auto catalog = ReadCatalogs();
            return catalog;
        }

        std::size_t RandomIndex() {
            static std::mt19937 engine{std::random_device{}()};
            return engine();
        }
    }

    ConversionTheme PickConversionTheme() {
        const auto* theme = ChooseConversionTheme(Catalog(), settings::Effective()->GetString("MainMenu", "sMenuMusic", ""), RandomIndex());
        return theme ? *theme : ConversionTheme{};
    }

    std::string PickConversionLoading() {
        const auto& loading = Catalog().loading;
        return loading.empty() ? std::string{} : loading[RandomIndex() % loading.size()];
    }
}
