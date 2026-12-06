#pragma once
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "hud/UiText.h"

namespace fusionhud::lists {
    enum class Sort : unsigned { Game, Name, Weight, Value, Ratio, Count, StackWeight, Damage, DPS, Armor, FireRate, Range, Accuracy, Health, Rads };
    struct Stats {
        double weight{-1}, value{-1}, count{-1}, stackWeight{-1}, damage{-1}, dps{-1}, armor{-1}, fireRate{-1}, range{-1},
            accuracy{-1}, health{-1}, rads{-1};
    };
    inline constexpr std::array kStatFields{&Stats::weight, &Stats::value, &Stats::count, &Stats::stackWeight, &Stats::damage,
                                            &Stats::dps, &Stats::armor, &Stats::fireRate, &Stats::range, &Stats::accuracy,
                                            &Stats::health, &Stats::rads};
    inline bool ValidStat(double value) { return std::isfinite(value) && value >= 0; }
    inline double StatNumber(std::string_view text) {
        if (text.empty()) return -1;
        double value{-1};
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        return error == std::errc{} && (end == text.data() + text.size() || std::string_view{end, text.data() + text.size()} == "%") &&
            ValidStat(value) ? value : -1;
    }
    inline void SetCount(Stats& stats, double count) {
        stats.count = ValidStat(count) ? count : -1;
        const auto total = stats.weight * stats.count;
        stats.stackWeight = ValidStat(stats.weight) && ValidStat(stats.count) && ValidStat(total) ? total : -1;
    }
    // One row of the engine's ItemCardInfoList (PopulateItemCardInfo).
    struct StatRow {
        std::string_view text, id;
        double value{-1};
        int damageType{-1};
    };
    inline Stats CardStats(std::span<const StatRow> rows) {
        Stats stats;
        for (const auto& row : rows) {
            if (!ValidStat(row.value) || row.damageType == 10) continue;
            const auto add = [&](double& value) { value = std::max(0.0, value) + row.value; };
            if (row.text == "$dmg") add(stats.damage);
            else if (row.text == "$dr") add(stats.armor);
            else if (row.text == "$ROF" || row.id == "Stats_ROF") stats.fireRate = row.value;
            else if (row.text == "$rng") stats.range = row.value;
            else if (row.text == "$acc") stats.accuracy = row.value;
            else if (row.text == "$hp" || row.text == "HP" || row.id == "Stats_Health") add(stats.health);
            else if (row.text == "$rad" || row.text == "Rads" || row.id == "Stats_Rads") add(stats.rads);
            else if (row.text == "DPS" || row.id == "DPS") stats.dps = row.value;
        }
        if (stats.dps < 0 && stats.damage >= 0 && stats.fireRate >= 0) stats.dps = stats.damage * stats.fireRate / 60.0;
        for (const auto member : kStatFields)
            if (!ValidStat(stats.*member)) stats.*member = -1;
        return stats;
    }
    inline double Key(Stats stats, Sort sort) {
        switch (sort) {
            case Sort::Weight: return stats.weight;
            case Sort::Value: return stats.value;
            case Sort::Count: return stats.count;
            case Sort::StackWeight: return stats.stackWeight;
            case Sort::Damage: return stats.damage;
            case Sort::DPS: return stats.dps;
            case Sort::Armor: return stats.armor;
            case Sort::FireRate: return stats.fireRate;
            case Sort::Range: return stats.range;
            case Sort::Accuracy: return stats.accuracy;
            case Sort::Health: return stats.health;
            case Sort::Rads: return stats.rads;
            default: break;
        }
        if (stats.weight < 0 || stats.value < 0 || !std::isfinite(stats.weight) || !std::isfinite(stats.value)) return -1;
        return stats.weight == 0 ? (stats.value > 0 ? std::numeric_limits<double>::infinity() : 0) : stats.value / stats.weight;
    }
    inline bool Before(double a, double b, bool descending) {
        const bool missingA = std::isnan(a) || a < 0;
        const bool missingB = std::isnan(b) || b < 0;
        if (missingA != missingB) return !missingA;
        if (missingA) return false;
        return descending ? a > b : a < b;
    }
    inline std::string NameKey(std::string_view value) {
        std::string result(value);
        for (auto& c : result)
            if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        return result;
    }
    struct Order {
        Sort sort{Sort::Game};
        bool descending{};
        bool operator==(const Order&) const = default;
    };
    inline Order Click(Order order, Sort sort) { return {sort, order.sort == sort ? !order.descending : sort >= Sort::Weight}; }
    inline std::vector<Sort> Pool(std::span<const Stats> rows) {
        std::vector<Sort> pool{Sort::Weight, Sort::Value, Sort::Ratio};
        for (auto mode = static_cast<unsigned>(Sort::Count); mode <= static_cast<unsigned>(Sort::Rads); ++mode)
            if (std::ranges::any_of(rows, [&](const Stats& stats) { return Key(stats, static_cast<Sort>(mode)) >= 0; }))
                pool.push_back(static_cast<Sort>(mode));
        return pool;
    }
    inline constexpr std::size_t kColumnsPerPage = 3;
    inline std::size_t ColumnPages(std::span<const Sort> pool) { return std::max<std::size_t>(1, (pool.size() + kColumnsPerPage - 1) / kColumnsPerPage); }
    inline std::span<const Sort> PageColumns(std::span<const Sort> pool, std::size_t page) {
        const auto first = std::min(page % ColumnPages(pool) * kColumnsPerPage, pool.size());
        return pool.subspan(first, std::min(kColumnsPerPage, pool.size() - first));
    }
    inline std::size_t PageOf(std::span<const Sort> pool, Sort sort, std::size_t page) {
        const auto found = std::ranges::find(pool, sort);
        return found == pool.end() ? page : static_cast<std::size_t>(found - pool.begin()) / kColumnsPerPage;
    }
    inline Order Next(Order order, std::span<const Sort> pool) {
        std::vector<Sort> modes{Sort::Game, Sort::Name};
        modes.insert(modes.end(), pool.begin(), pool.end());
        const auto at = std::ranges::find(modes, order.sort);
        const auto next = at == modes.end() ? modes.front() : modes[static_cast<std::size_t>(at - modes.begin() + 1) % modes.size()];
        return Click(order, next);
    }
    inline constexpr std::array<std::string_view, 15> kColumns{"Game", "Name", "WT", "VAL", "V/W", "QTY", "SWT", "DMG", "DPS",
                                                               "ARM", "ROF", "RNG", "ACC", "HP", "RAD"};
    // The heading of a column in the game's language; kColumns keeps the English.
    inline std::string ColumnLabel(Sort sort) {
        switch (sort) {
            case Sort::Game: return fusionhud::i18n::Text("$FusionHUD_ColumnGame", "Game");
            case Sort::Name: return fusionhud::i18n::Text("$FusionHUD_ColumnName", "Name");
            case Sort::Weight: return fusionhud::i18n::Text("$FusionHUD_ColumnWT", "WT");
            case Sort::Value: return fusionhud::i18n::Text("$FusionHUD_ColumnVAL", "VAL");
            case Sort::Ratio: return fusionhud::i18n::Text("$FusionHUD_ColumnVW", "V/W");
            case Sort::Count: return fusionhud::i18n::Text("$FusionHUD_ColumnQTY", "QTY");
            case Sort::StackWeight: return fusionhud::i18n::Text("$FusionHUD_ColumnSWT", "SWT");
            case Sort::Damage: return fusionhud::i18n::Text("$FusionHUD_ColumnDMG", "DMG");
            case Sort::DPS: return "DPS";
            case Sort::Armor: return fusionhud::i18n::Text("$FusionHUD_ColumnARM", "ARM");
            case Sort::FireRate: return fusionhud::i18n::Text("$FusionHUD_ColumnROF", "ROF");
            case Sort::Range: return fusionhud::i18n::Text("$FusionHUD_ColumnRNG", "RNG");
            case Sort::Accuracy: return fusionhud::i18n::Text("$FusionHUD_ColumnACC", "ACC");
            case Sort::Health: return "HP";
            case Sort::Rads: return "RAD";
        }
        return {};
    }
    // A cell with its column's decimals; "--" when the row has no value.
    inline std::string Cell(const Stats& stats, Sort sort) {
        const auto value = Key(stats, sort);
        if (!std::isfinite(value) || value < 0) return "--";
        const int decimals = sort == Sort::Weight || sort == Sort::StackWeight ? 2 : sort == Sort::Ratio || sort == Sort::DPS ? 1 : 0;
        char buffer[32]{};
        const auto [end, error] = std::to_chars(buffer, buffer + sizeof(buffer), value, std::chars_format::fixed, decimals);
        std::string text(buffer, error == std::errc{} ? end : buffer);
        if (text.find('.') != std::string::npos) {
            while (text.ends_with('0')) text.pop_back();
            if (text.ends_with('.')) text.pop_back();
        }
        return text == "-0" ? "0" : text;
    }
    inline std::optional<double> TotalWeight(std::span<const Stats> rows) {
        double total{};
        for (const auto& stats : rows) {
            if (stats.weight < 0 || stats.count < 0) return std::nullopt;
            total += stats.weight * stats.count;
        }
        return std::isfinite(total) ? std::optional{total} : std::nullopt;
    }
    inline bool Matches(std::string_view text, std::string_view query) {
        const auto name = NameKey(text);
        const auto words = NameKey(query);
        std::size_t start{};
        while (start < words.size()) {
            const auto end = words.find(' ', start);
            const auto word = std::string_view(words).substr(start, end == std::string::npos ? words.size() - start : end - start);
            if (!word.empty() && name.find(word) == std::string::npos) return false;
            if (end == std::string::npos) break;
            start = end + 1;
        }
        return true;
    }

    struct KeyringRow {
        std::size_t index;
        bool header{};
        bool operator==(const KeyringRow&) const = default;
    };
    inline std::vector<KeyringRow> ProjectKeyring(std::size_t count, std::span<const std::size_t> keys, bool expanded) {
        std::vector<KeyringRow> rows;
        std::size_t key{};
        for (std::size_t i = 0; i < count; ++i) {
            if (key < keys.size() && keys[key] == i) {
                if (key == 0) {
                    rows.push_back({i, true});
                    if (expanded)
                        for (const auto index : keys) rows.push_back({index});
                }
                ++key;
            } else rows.push_back({i});
        }
        return rows;
    }

    // A key's list label: its own name, else the base form's when the stack's is empty or the game's placeholder.
    inline std::string KeyName(std::string_view text, std::string_view baseName) {
        return (text.empty() || text == "<Missing Name>") && !baseName.empty() ? std::string(baseName) : std::string(text);
    }

    struct Options {
        bool enabled{true}, icons{true}, iconColors{true}, search{true};
        bool pipboy{true}, container{true}, trade{true}, quickLoot{true};
        bool descending{}, remember{true};
        bool quickLootHidden{};
        Sort sort{Sort::Game};
        template <class Document>
        static Options From(const Document& ini) {
            Options out;
            out.enabled = ini.GetBool("ItemLists", "bEnabled", true);
            out.icons = ini.GetBool("ItemLists", "bIcons", true);
            out.iconColors = ini.GetBool("ItemLists", "bIconColors", true);
            out.search = ini.GetBool("ItemLists", "bSearch", true);
            out.pipboy = ini.GetBool("PipboyList", "bEnabled", true);
            out.container = ini.GetBool("Transfer", "bListEnhancements", true);
            out.trade = ini.GetBool("Transfer", "bVendorListEnhancements", true);
            out.quickLoot = ini.GetBool("QuickLoot", "bListEnhancements", true);
            out.quickLootHidden = ini.GetBool("QuickLoot", "bHideCompletely", false);
            out.descending = ini.GetBool("ItemLists", "bDescending", false);
            out.remember = ini.GetBool("ItemLists", "bRememberSort", true);
            out.sort = static_cast<Sort>(std::clamp<std::int64_t>(ini.GetInt("ItemLists", "iSort", 0), 0, static_cast<std::int64_t>(Sort::Rads)));
            return out;
        }
    };
}
