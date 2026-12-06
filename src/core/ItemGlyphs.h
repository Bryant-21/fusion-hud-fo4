#pragma once
#include "fusionframework/icons/Catalog.h"
#include "fusionframework/icons/Raster.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <mutex>
#include <string_view>
#include <utility>

namespace fusionhud::glyphs {
namespace icons = fusionframework::icons;

inline constexpr int kSize = 256;

inline icons::Icon Spell()
{
    constexpr std::array<std::array<float, 3>, 3> sparkles{{{0.42F, 0.58F, 0.40F}, {0.79F, 0.21F, 0.19F}, {0.82F, 0.74F, 0.11F}}};
    const auto inside = [&](float x, float y) {
        for (const auto& [cx, cy, r] : sparkles)
            if (std::sqrt(std::abs(x - cx) / r) + std::sqrt(std::abs(y - cy) / r) <= 1.0F) return true;
        return false;
    };
    icons::Icon icon;
    for (int y = 0; y < kSize; ++y)
        for (int x = 0; x < kSize;) {
            const auto at = [&](int px) { return inside((px + 0.5F) / kSize, (y + 0.5F) / kSize); };
            if (!at(x)) { ++x; continue; }
            int end = x + 1;
            while (end < kSize && at(end)) ++end;
            icon.push_back({x, y, end - x, 255});
            x = end;
        }
    return icon;
}

// [IconLibrary]'s tag icons (core/ItemSorterRules.h kTagIcons), 128 x 128 catalog-encoded, baked by tools/gen_tag_glyphs.py.
inline constexpr std::pair<std::string_view, std::string_view> kTagArt[]{
#include "TagGlyphArt.inc"
};

// Any thread.
inline icons::Icon Find(std::string_view name, int grid)
{
    if (name == "spell") return icons::Downsample(Spell(), kSize, grid);
    const auto art = std::ranges::find(kTagArt, name, &std::pair<std::string_view, std::string_view>::first);
    if (art == std::end(kTagArt)) return {};
    // Decoded once per size: lists ask on every refresh.
    static std::mutex mutex;
    static std::map<std::pair<std::string_view, int>, icons::Icon> decoded;
    const std::scoped_lock lock(mutex);
    auto [at, added] = decoded.try_emplace({art->first, grid});
    if (added) at->second = icons::Downsample(icons::DecodeIcon(art->second), icons::kArmorIconSize, grid);
    return at->second;
}
}
