#pragma once
#include "core/ItemSorterRules.h"
#include "core/ListRules.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fusionhud::exchange {
    enum class Tab : int { All, Weapons, Apparel, Aid, Misc, Junk, Mods, Ammo };
    inline constexpr std::array<std::string_view, 8> kTabLabels{"ALL", "WEAPONS", "APPAREL", "AID", "MISC", "JUNK", "MODS", "AMMO"};

    struct Row {
        std::string name;
        std::uint32_t count{}, selected{}, price{}, stars{};
        Tab category{Tab::Misc};
        double weight{-1};
        bool countKnown{true};
        const void* object{};   // RE::TESBoundObject*: icon and card
        const void* extra{};    // RE::ExtraDataList*
        const void* preview{};  // RE::TESBoundObject* whose model shows while the row is focused
        int group{itemsorter::kNoGroup};  // [ItemSorter] category: rows sort by it first
        std::uint32_t radBadge{};
        std::vector<lists::CardRow> card;
    };
    struct Frame {
        std::uint64_t revision{};
        bool buying{}, finiteStock{}, busy{};
        std::uint32_t balance{}, balanceCap{};
        std::string currency{"currency.caps"}, title, playerTitle, otherTitle, help, notice, warning;
        std::vector<Row> rows;
    };

    enum class Side { Player, Other };
    constexpr Side SourceSide(const Frame& frame) { return frame.buying ? Side::Other : Side::Player; }

    inline std::uint64_t Total(const Frame& frame) {
        std::uint64_t total{};
        for (const auto& row : frame.rows) total += std::uint64_t(row.selected) * row.price;
        return total;
    }
    // The balance once the trade completes (it may go negative while buying past it).
    inline std::int64_t After(const Frame& frame) {
        const auto total = static_cast<std::int64_t>(Total(frame));
        return frame.buying ? std::int64_t(frame.balance) - total : std::int64_t(frame.balance) + total;
    }

    inline std::uint32_t Shown(const Frame& frame, const Row& row, Side side) {
        if (side != SourceSide(frame)) return row.selected;
        return row.count > row.selected ? row.count - row.selected : 0;
    }
    // A source row can take one more: the currency covers it (buying) or the cap leaves room (selling), and a finite
    // stock has one left. Rows already chosen are always movable back.
    inline bool Affordable(const Frame& frame, const Row& row, Side side) {
        if (side != SourceSide(frame)) return true;
        const auto total = Total(frame);
        if (frame.buying) return total + row.price <= frame.balance && (!frame.finiteStock || row.count > row.selected);
        return !frame.balanceCap || std::uint64_t(frame.balance) + total + row.price <= frame.balanceCap;
    }

    inline std::string_view MoveAction(const Frame& frame, Side side, bool all) {
        if (side == SourceSide(frame)) return all ? "addAll" : "add";
        return all ? "removeAll" : "remove";
    }

    // Which rows a side lists under a tab and search, in order (each [ItemSorter] category together): a source row
    // shows while it has any left (a vendor's row with an unknown count always does), the other side's while one is chosen.
    inline std::vector<std::size_t> Listed(const Frame& frame, Side side, Tab tab, std::string_view query = {},
                                           lists::Order order = {}) {
        std::vector<std::size_t> rows;
        for (std::size_t i = 0; i < frame.rows.size(); ++i) {
            const auto& row = frame.rows[i];
            if (tab != Tab::All && row.category != tab) continue;
            if (!query.empty() && !lists::Matches(row.name, query)) continue;
            const bool shown = side == SourceSide(frame) ? (frame.buying && !row.countKnown) || Shown(frame, row, side) > 0 : row.selected > 0;
            if (shown) rows.push_back(i);
        }
        const auto byCategory = [&] {
            std::ranges::stable_sort(rows, {}, [&](std::size_t at) { return frame.rows[at].group; });
            return rows;
        };
        if (order.sort == lists::Sort::Game) return byCategory();
        const auto stats = [&](std::size_t i) {
            const auto& row = frame.rows[i];
            lists::Stats out;
            out.weight = row.weight;
            out.value = row.price;
            lists::SetCount(out, row.countKnown || side != SourceSide(frame) ? Shown(frame, row, side) : -1.0);
            return out;
        };
        std::ranges::stable_sort(rows, [&](std::size_t a, std::size_t b) {
            if (order.sort == lists::Sort::Name) {
                const auto left = lists::NameKey(frame.rows[a].name), right = lists::NameKey(frame.rows[b].name);
                return order.descending ? left > right : left < right;
            }
            return lists::Before(lists::Key(stats(a), order.sort), lists::Key(stats(b), order.sort), order.descending);
        });
        return byCategory();
    }
    inline std::array<bool, kTabLabels.size()> TabsWithRows(const Frame& frame) {
        std::array<bool, kTabLabels.size()> enabled{};
        enabled[0] = true;
        for (const auto& row : frame.rows) enabled[static_cast<std::size_t>(row.category)] = true;
        return enabled;
    }

    struct Confirmation {
        std::uint32_t items{};
        std::uint64_t total{};
        bool allowed{};
    };
    inline Confirmation Confirm(const Frame& frame) {
        Confirmation confirmation{.total = Total(frame)};
        for (const auto& row : frame.rows) confirmation.items += row.selected;
        const auto after = After(frame);
        confirmation.allowed = !frame.busy && confirmation.items > 0 && after >= 0 &&
                               (frame.buying || !frame.balanceCap || after <= std::int64_t(frame.balanceCap));
        return confirmation;
    }
}
