#pragma once
#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/QuickLootRules.h"
#include "core/WeaponDps.h"
#include "hud/UiText.h"

namespace fusionhud::lists {
    enum class Sort : unsigned { Game, Name, Weight, Value, Ratio, Count, StackWeight, Damage, DPS, Armor, FireRate, Range, Accuracy, Health, Rads, Speed };
    inline constexpr std::size_t kSortCount = static_cast<std::size_t>(Sort::Speed) + 1;
    struct Stats {
        double weight{-1}, value{-1}, count{-1}, stackWeight{-1}, damage{-1}, dps{-1}, armor{-1}, fireRate{-1}, range{-1},
            accuracy{-1}, health{-1}, rads{-1}, speed{-1};
        int speedWord{-1};
    };
    inline constexpr std::array kStatFields{&Stats::weight, &Stats::value, &Stats::count, &Stats::stackWeight, &Stats::damage,
                                            &Stats::dps, &Stats::armor, &Stats::fireRate, &Stats::range, &Stats::accuracy,
                                            &Stats::health, &Stats::rads, &Stats::speed};
    // The item card's melee speed words, slowest first: the game's own translation keys.
    struct SpeedWord {
        std::string_view key, english;
    };
    inline constexpr std::array<SpeedWord, 5> kSpeedWords{
        {{"$VERY SLOW", "Very Slow"}, {"$SLOW", "Slow"}, {"$MEDIUM", "Medium"}, {"$FAST", "Fast"}, {"$VERY FAST", "Very Fast"}}};
    inline int SpeedWordOf(std::string_view text) {
        const auto found = std::ranges::find(kSpeedWords, text, &SpeedWord::key);
        return found == kSpeedWords.end() ? -1 : static_cast<int>(found - kSpeedWords.begin());
    }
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
        std::string_view word;
    };
    inline Stats CardStats(std::span<const StatRow> rows, double fireRateMult = kFireRateMult) {
        Stats stats;
        for (const auto& row : rows) {
            if (row.text == "$speed") stats.speedWord = SpeedWordOf(row.word);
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
        if (stats.dps < 0 && stats.damage >= 0 && stats.fireRate >= 0) stats.dps = WeaponDps(stats.damage, stats.fireRate, fireRateMult);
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
            case Sort::Speed: return stats.speed;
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
    // [ItemSorter] categories come first in the game's order and by name; a number column sorts the whole list.
    inline bool ByCategory(Order order) { return order.sort < Sort::Weight; }
    inline Order Click(Order order, Sort sort) { const bool first = sort >= Sort::Weight;
        if (order.sort != sort) return {sort, first};
        return order.descending == first ? Order{sort, !first} : Order{}; }
    // Indexed by Sort.
    using Columns = std::array<bool, kSortCount>;
    inline constexpr Columns kAllColumns = [] {
        Columns all{};
        all.fill(true);
        return all;
    }();
    inline std::vector<Sort> Pool(std::span<const Stats> rows, const Columns& shown = kAllColumns) {
        std::vector<Sort> pool;
        for (auto mode = static_cast<std::size_t>(Sort::Weight); mode < kSortCount; ++mode) {
            const auto sort = static_cast<Sort>(mode);
            if (shown[mode] && (sort <= Sort::Ratio || std::ranges::any_of(rows, [&](const Stats& stats) { return Key(stats, sort) >= 0; })))
                pool.push_back(sort);
        }
        return pool;
    }
    // The columns of a list that already ends in the price, which is its value.
    inline std::vector<Sort> BesidePrice(std::vector<Sort> pool) {
        std::erase(pool, Sort::Value);
        return pool;
    }
    inline constexpr std::size_t kColumnsPerPage = 3;
    inline std::size_t ColumnPages(std::span<const Sort> pool, std::size_t limit = kColumnsPerPage) { return std::max<std::size_t>(1, (pool.size() + limit - 1) / limit); }
    inline std::span<const Sort> PageColumns(std::span<const Sort> pool, std::size_t page, std::size_t limit = kColumnsPerPage) {
        const auto first = std::min(page % ColumnPages(pool, limit) * limit, pool.size());
        return pool.subspan(first, std::min(limit, pool.size() - first));
    }
    inline std::size_t PageOf(std::span<const Sort> pool, Sort sort, std::size_t page, std::size_t limit = kColumnsPerPage) {
        const auto found = std::ranges::find(pool, sort);
        return found == pool.end() ? page : static_cast<std::size_t>(found - pool.begin()) / limit;
    }
    inline Order Next(Order order, std::span<const Sort> pool) {
        std::vector<Sort> modes{Sort::Game, Sort::Name};
        modes.insert(modes.end(), pool.begin(), pool.end());
        const auto at = std::ranges::find(modes, order.sort);
        const auto next = at == modes.end() ? modes.front() : modes[static_cast<std::size_t>(at - modes.begin() + 1) % modes.size()];
        return Click(order, next);
    }
    inline constexpr std::array<std::string_view, kSortCount> kColumns{"Game", "Name", "WT", "VAL", "V/W", "QTY", "SWT", "DMG", "DPS",
                                                                       "ARM", "ROF", "RNG", "ACC", "HP", "RAD", "SPD"};
    // Indexed by Sort; empty keeps the heading.
    using ColumnNames = std::array<std::string, kSortCount>;
    inline std::string_view Trim(std::string_view text) {
        while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
        while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) text.remove_suffix(1);
        return text;
    }
    inline ColumnNames ParseColumnNames(std::string_view text) {
        ColumnNames names;
        while (!text.empty()) {
            const auto comma = text.find(',');
            const auto pair = text.substr(0, comma);
            text = comma == std::string_view::npos ? std::string_view{} : text.substr(comma + 1);
            const auto arrow = pair.find('>');
            if (arrow == std::string_view::npos) continue;
            const auto id = Trim(pair.substr(0, arrow));
            const auto label = Trim(pair.substr(arrow + 1));
            if (label.empty()) continue;
            for (auto column = static_cast<std::size_t>(Sort::Weight); column < kSortCount; ++column)
                if (std::ranges::equal(id, kColumns[column], [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) ==
                                                                                       std::tolower(static_cast<unsigned char>(b)); }))
                    names[column] = std::string(label);
        }
        return names;
    }
    inline std::string ColumnLabel(Sort sort, std::span<const std::string> names = {}) {
        if (const auto index = static_cast<std::size_t>(sort); index < names.size() && !names[index].empty()) return names[index];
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
            case Sort::Speed: return fusionhud::i18n::Text("$FusionHUD_ColumnSPD", "SPD");
        }
        return {};
    }
    inline std::string Cell(const Stats& stats, Sort sort) {
        if (sort == Sort::Speed && stats.speedWord >= 0 && stats.speedWord < static_cast<int>(kSpeedWords.size())) {
            const auto& word = kSpeedWords[static_cast<std::size_t>(stats.speedWord)];
            return fusionhud::i18n::Text(word.key, word.english);
        }
        const auto value = Key(stats, sort);
        if (!std::isfinite(value) || value < 0) return "--";
        const int decimals = sort == Sort::Weight || sort == Sort::StackWeight || sort == Sort::Speed ? 2
            : sort == Sort::Ratio || (sort == Sort::DPS && value < 1000)                             ? 1
                                                                                                     : 0;
        char buffer[32]{};
        const auto [end, error] = std::to_chars(buffer, buffer + sizeof(buffer), value, std::chars_format::fixed, decimals);
        std::string text(buffer, error == std::errc{} ? end : buffer);
        if (text.find('.') != std::string::npos) {
            while (text.ends_with('0') && !(sort == Sort::Speed && text[text.size() - 2] == '.')) text.pop_back();
            if (text.ends_with('.')) text.pop_back();
        }
        return text == "-0" ? "0" : text;
    }

    inline double RadShare(const Stats& stats) {
        if (!ValidStat(stats.rads) || stats.rads <= 0) return -1;
        return stats.rads / (stats.rads + std::max(0.0, stats.health));
    }
    inline std::uint32_t Mix(std::uint32_t from, std::uint32_t to, double t) {
        std::uint32_t out{};
        for (int shift = 0; shift < 32; shift += 8) {
            const double a = (from >> shift) & 0xFF, b = (to >> shift) & 0xFF;
            out |= static_cast<std::uint32_t>(std::lround(a + (b - a) * t)) << shift;
        }
        return out;
    }
    inline std::uint32_t RadColor(double share, std::uint32_t low, std::uint32_t mid, std::uint32_t high) {
        const auto t = std::clamp(std::isfinite(share) ? share : 1.0, 0.0, 1.0);
        return t <= 0.5 ? Mix(low, mid, t * 2) : Mix(mid, high, (t - 0.5) * 2);
    }

    // Digit keys only: the row has room for one character.
    inline std::string QuickkeyLabel(std::uint32_t virtualKey) {
        if (virtualKey >= 0x30 && virtualKey <= 0x39) return std::string(1, static_cast<char>(virtualKey));
        if (virtualKey >= 0x60 && virtualKey <= 0x69) return std::string(1, static_cast<char>('0' + virtualKey - 0x60));
        return {};
    }

    struct CardRow {
        std::string label, value;
        bool operator==(const CardRow&) const = default;
    };
    inline std::string FormIdText(std::uint32_t id) {
        constexpr char kHex[] = "0123456789ABCDEF";
        std::string text(8, '0');
        for (int i = 7; i >= 0; --i, id >>= 4) text[static_cast<std::size_t>(i)] = kHex[id & 0xF];
        return text;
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
        bool folders{true}, foldersLast{}, folderBack{true}, keyring{true};
        int quickLootRows{quicklootrules::kDefaultRows};
        std::string quickLootComponents{"below"};
        // Pinning orders only the list Fusion HUD draws: with [QuickLoot] bEnabled off the game's list keeps its order.
        quicklootrules::Pins pins;
        Sort sort{Sort::Game};
        Columns columns{kAllColumns};
        ColumnNames names;
        std::size_t pageSize{kColumnsPerPage};
        bool dividers{}, radBadge{true}, favoriteNumbers{true}, shownWeight{true};
        bool cardDps{true}, cardValuePerWeight{true}, cardFormId{};
        float iconScale{1};
        template <class Document>
        static Options From(const Document& ini) {
            Options out;
            out.enabled = ini.GetBool("ItemLists", "bEnabled", true);
            out.icons = ini.GetString("Icons", "sStyle", std::string("dynamic")) != "none";
            out.iconColors = ini.GetString("General", "sIconColors", std::string("colored")) != "monochrome";
            out.search = ini.GetBool("ItemLists", "bSearch", true);
            out.pipboy = ini.GetBool("PipboyList", "bListEnhancements", false);
            out.container = ini.GetBool("Transfer", "bListEnhancements", true);
            out.trade = ini.GetBool("Transfer", "bVendorListEnhancements", true);
            out.quickLoot = ini.GetBool("QuickLoot", "bListEnhancements", true);
            out.quickLootHidden = ini.GetBool("QuickLoot", "bHideCompletely", false);
            out.folders = ini.GetBool("PipboyList", "bFolders", true);
            out.foldersLast = ini.GetString("PipboyList", "sFolderPlacement", std::string("first")) == "last";
            out.folderBack = ini.GetBool("PipboyList", "bFolderBackOnCancel", true);
            out.keyring = ini.GetBool("PipboyList", "bKeyring", true);
            out.quickLootRows = quicklootrules::Rows(ini.GetInt("QuickLoot", "iRows", quicklootrules::kDefaultRows));
            out.quickLootComponents = ini.GetString("QuickLoot", "sComponents", out.quickLootComponents);
            const bool drawn = ini.GetBool("QuickLoot", "bEnabled", true);
            out.pins = {drawn && ini.GetBool("QuickLoot", "bPinQuestItems", true), drawn && ini.GetBool("QuickLoot", "bPinLegendary", true),
                        drawn && ini.GetBool("QuickLoot", "bPinCaps", true), drawn && ini.GetBool("QuickLoot", "bPinAmmo", false)};
            out.descending = ini.GetBool("ItemLists", "bDescending", false);
            out.remember = ini.GetBool("ItemLists", "bRememberSort", true);
            out.sort = static_cast<Sort>(std::clamp<std::int64_t>(ini.GetInt("ItemLists", "iSort", 0), 0, static_cast<std::int64_t>(Sort::Speed)));
            constexpr std::array<const char*, kSortCount> kSwitches{
                "", "", "bColumnWeight", "bColumnValue", "bColumnValuePerWeight", "bColumnCount", "bColumnStackWeight", "bColumnDamage",
                "bColumnDPS", "bColumnArmor", "bColumnFireRate", "bColumnRange", "bColumnAccuracy", "bColumnHealth", "bColumnRads",
                "bColumnSpeed"};
            for (auto column = static_cast<std::size_t>(Sort::Weight); column < kSortCount; ++column)
                out.columns[column] = ini.GetBool("ItemLists", kSwitches[column], true);
            out.names = ParseColumnNames(ini.GetString("ItemLists", "sColumnNames", std::string()));
            out.pageSize = static_cast<std::size_t>(std::clamp<std::int64_t>(ini.GetInt("ItemLists", "iColumnsPerPage", 3), 3, 6));
            out.dividers = ini.GetBool("ItemLists", "bColumnDividers", false);
            out.radBadge = ini.GetBool("ItemLists", "bRadBadge", true);
            out.favoriteNumbers = ini.GetBool("ItemLists", "bFavoriteNumbers", true);
            out.shownWeight = ini.GetBool("ItemLists", "bShownWeight", true);
            out.cardDps = ini.GetBool("ItemLists", "bCardDPS", true);
            out.cardValuePerWeight = ini.GetBool("ItemLists", "bCardValuePerWeight", true);
            out.cardFormId = ini.GetBool("ItemLists", "bCardFormID", false);
            out.iconScale = static_cast<float>(std::clamp<std::int64_t>(ini.GetInt("Icons", "iSize", 100), 50, 200)) / 100.0F;
            return out;
        }
    };

    inline std::vector<CardRow> CardRows(const Options& options, const Stats& stats, bool weapon, bool cardHasDps, std::uint32_t formId,
                                         std::string_view plugin) {
        std::vector<CardRow> rows;
        if (options.cardDps && weapon && !cardHasDps && ValidStat(stats.dps))
            rows.push_back({fusionhud::i18n::Text("$FusionHUD_CardDPS", "DPS"), Cell(stats, Sort::DPS)});
        if (options.cardValuePerWeight && ValidStat(stats.value) && ValidStat(stats.weight) && stats.weight > 0) {
            char buffer[32]{};
            const auto [end, error] = std::to_chars(buffer, buffer + sizeof(buffer), stats.value / stats.weight, std::chars_format::fixed, 1);
            if (error == std::errc{}) rows.push_back({fusionhud::i18n::Text("$FusionHUD_CardValuePerWeight", "Value/Weight"), std::string(buffer, end)});
        }
        if (options.cardFormId) {
            rows.push_back({fusionhud::i18n::Text("$FusionHUD_CardFormID", "Form ID"), FormIdText(formId)});
            if (!plugin.empty()) rows.push_back({fusionhud::i18n::Text("$FusionHUD_CardPlugin", "Plugin"), std::string(plugin)});
        }
        return rows;
    }
}
