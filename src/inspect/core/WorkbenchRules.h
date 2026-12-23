#pragma once
#include "core/ListRules.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace fusionhud::inspect::workbench {
    struct ModRow {
        bool fitted{}, looseMod{}, enabled{}, hasRequired{}, perkLocked{};
    };
    // The stock dims a row neither enabled nor holding what it needs, and a locked perk refuses it. The fitted mod stays
    // in view, and a loose one in the inventory costs nothing.
    inline bool Craftable(const ModRow& row) { return row.fitted || row.looseMod || ((row.enabled || row.hasRequired) && !row.perkLocked); }

    inline bool Shown(std::string_view text, std::string_view query, bool craftableOnly, const ModRow& row) {
        return lists::Matches(text, query) && (!craftableOnly || Craftable(row));
    }

    // Picks as ListFilterer.ClampIndex does.
    inline std::optional<std::size_t> Reselect(std::span<const bool> shown, std::size_t selected) {
        if (selected < shown.size() && shown[selected]) return selected;
        for (auto i = selected + 1; i < shown.size(); ++i)
            if (shown[i]) return i;
        for (auto i = std::min(selected, shown.size()); i-- > 0;)
            if (shown[i]) return i;
        return std::nullopt;
    }

    // BSScrollingList.scrollPosition counts the shown entries above its first row: the position that keeps the shown
    // entry `rank` in view of `rows` rows.
    inline std::size_t ScrollTo(std::size_t rank, std::size_t scroll, std::size_t rows) {
        if (rank < scroll) return rank;
        if (rows > 0 && rank >= scroll + rows) return rank + 1 - rows;
        return scroll;
    }

    enum class Made { Other, Aid, Weapon, Armor };
    inline Made Majority(std::span<const Made> made) {
        std::array<std::size_t, 4> counts{};
        for (const auto kind : made) ++counts[static_cast<std::size_t>(kind)];
        auto best = Made::Other;
        for (const auto kind : {Made::Aid, Made::Weapon, Made::Armor})
            if (counts[static_cast<std::size_t>(kind)] > counts[static_cast<std::size_t>(best)]) best = kind;
        return best;
    }

    inline std::vector<lists::Sort> Columns(Made made, bool counted, const lists::Columns& shown) {
        using lists::Sort;
        std::vector<Sort> columns;
        if (made == Made::Aid) columns = counted ? std::vector{Sort::Health, Sort::Rads, Sort::Count} : std::vector{Sort::Health, Sort::Rads};
        else if (made == Made::Weapon) columns = {Sort::Damage, Sort::DPS};
        else if (made == Made::Armor) columns = {Sort::Armor};
        columns.insert(columns.end(), {Sort::Weight, Sort::Value, Sort::Ratio});
        std::erase_if(columns, [&](Sort column) { return !shown[static_cast<std::size_t>(column)]; });
        return columns;
    }

    inline constexpr int kStockPerkCards = 2;
    inline int PerkCards(int setting, std::size_t perks) {
        return static_cast<int>(std::min<std::size_t>(static_cast<std::size_t>(std::clamp(setting, kStockPerkCards, 8)), perks));
    }

    struct Box {
        float x{}, y{}, w{}, h{};
    };
    struct CardPlaces {
        float scale{1};
        std::vector<Box> boxes;
    };
    // Fills `area` down from the first card, column by column; the cards shrink to fit, never grow.
    inline CardPlaces PerkCardPlaces(Box first, Box second, int count, Box area) {
        CardPlaces out;
        if (count <= 0 || first.w <= 0 || first.h <= 0) return out;
        const float gap = std::max(0.0F, second.y - first.y - first.h);
        const float high = area.y + area.h - first.y, wide = area.x + area.w - first.x;
        int rows = count;
        out.scale = 0;
        for (int r = count; r >= 1; --r) {
            const int columns = (count + r - 1) / r;
            const float scale = std::min({1.0F, high / (static_cast<float>(r) * (first.h + gap) - gap),
                                          wide / (static_cast<float>(columns) * (first.w + gap) - gap)});
            if (scale > out.scale) {
                out.scale = scale;
                rows = r;
            }
        }
        out.scale = std::max(out.scale, 0.0F);
        const float w = first.w * out.scale, h = first.h * out.scale, step = gap * out.scale;
        for (int i = 0; i < count; ++i) {
            const auto column = static_cast<float>(i / rows), row = static_cast<float>(i % rows);
            out.boxes.push_back({first.x + column * (w + step), first.y + row * (h + step), w, h});
        }
        return out;
    }

    // The stock pair stays where the menu put it; the rest repeat its arrangement pair by pair above it, no higher than
    // `top`, and shrink only when full-size pairs would not fit. `scale` is theirs.
    inline CardPlaces PerkCardsAbove(Box first, Box second, int count, float top) {
        CardPlaces out;
        if (count <= 0 || first.w <= 0 || first.h <= 0) return out;
        const float left = std::min(first.x, second.x), up = std::min(first.y, second.y);
        const Box pair{left, up, std::max(first.x + first.w, second.x + second.w) - left, std::max(first.y + first.h, second.y + second.h) - up};
        const float gap = std::max({0.0F, std::abs(second.x - first.x) - first.w, std::abs(second.y - first.y) - first.h});
        const int pairs = (count - 1) / kStockPerkCards;
        if (pairs > 0) out.scale = std::clamp((pair.y - top) / (static_cast<float>(pairs) * (pair.h + gap)), 0.0F, 1.0F);
        const float s = out.scale;
        for (int i = 0; i < count; ++i) {
            if (i < kStockPerkCards) {
                out.boxes.push_back(i == 0 ? first : second);
                continue;
            }
            const int extra = i - kStockPerkCards;
            // A pair's odd card out takes the slot nearer the stock pair.
            const bool alone = count % 2 == 1 && i == count - 1;
            const Box& slot = (alone ? second.y > first.y : extra % 2 == 1) ? second : first;
            const auto above = static_cast<float>(extra / 2 + 1);
            out.boxes.push_back({pair.x + pair.w * (1 - s) / 2 + (slot.x - pair.x) * s, pair.y - above * (pair.h + gap) * s + (slot.y - pair.y) * s,
                                 slot.w * s, slot.h * s});
        }
        return out;
    }
}
