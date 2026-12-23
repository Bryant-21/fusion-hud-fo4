#pragma once
#include "core/Images.h"
#include "fusionframework/icons/Raster.h"
#include "fusionui/GameIcons.h"
#include "kit/IconAtlasData.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

namespace fusionhud::itemicons {
    using InventoryArt = std::map<std::string, fusionframework::icons::Icon, std::less<>>;

    inline InventoryArt LoadInventoryArt(const std::filesystem::path& dir, std::string_view pack) {
        namespace raster = fusionframework::icons;
        // GameKey names fo3 art from the fnv column.
        if (pack == "fo3") pack = "fnv";
        if (std::ranges::find(fusionui::icons::GamePacks, pack) == fusionui::icons::GamePacks.end()) pack = "fo76";
        const std::string stem(pack);
        std::ifstream index(dir / (stem + ".json"));
        if (!index) return {};
        std::ostringstream json;
        json << index.rdbuf();
        const auto atlas = fusionui::kit::ParseIconAtlas(json.str());
        if (!atlas || atlas->width > 16384 || atlas->height > 16384 || atlas->texture != stem + ".dds") return {};
        std::ifstream texture(dir / atlas->texture, std::ios::binary | std::ios::ate);
        const auto bytes = texture.tellg();
        if (bytes <= 0 || bytes > 128 * 1024 * 1024) return {};
        std::vector<std::uint8_t> file(static_cast<std::size_t>(bytes));
        if (!texture.seekg(0).read(reinterpret_cast<char*>(file.data()), bytes)) return {};

        InventoryArt result;
        constexpr int side = raster::kArmorIconSize;
        for (const auto& [key, variants] : fusionui::icons::GameIcons) {
            if (!key.starts_with("item.") && key != "currency.caps" && key != "legendary.star" &&
                key != "reward.vaultboy" && key != "camp.category.power") continue;
            const auto match = atlas->icons.find(fusionui::icons::GameKey(pack, key));
            if (match == atlas->icons.end() || !match->second.mask) continue;
            const auto& rect = match->second.shape;
            if (rect.u0 < 0 || rect.v0 < 0 || rect.u1 > 1 || rect.v1 > 1 || rect.u1 <= rect.u0 || rect.v1 <= rect.v0) continue;
            const auto x0 = std::lround(rect.u0 * atlas->width), y0 = std::lround(rect.v0 * atlas->height);
            const auto w = std::lround(rect.u1 * atlas->width) - x0, h = std::lround(rect.v1 * atlas->height) - y0;
            if (w <= 0 || h <= 0 || w > 512 || h > 512) continue;
            const auto cell = images::DecodeDdsRegion(file, x0, y0, w, h);
            if (!cell) continue;
            raster::Icon runs;
            for (int y = 0; y < side; ++y) {
                const auto row = (2 * y + 1) * h / (2 * side) * w;
                for (int x = 0; x < side; ++x) {
                    const int alpha = cell->pixels[4 * (row + (2 * x + 1) * w / (2 * side)) + 3];
                    if (!alpha) continue;
                    if (!runs.empty() && runs.back().y == y && runs.back().x + runs.back().length == x && runs.back().alpha == alpha)
                        ++runs.back().length;
                    else runs.push_back({x, y, 1, alpha});
                }
            }
            if (!runs.empty()) result.emplace(key, std::move(runs));
        }
        return result;
    }
}
