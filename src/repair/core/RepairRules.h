#pragma once
#include <array>
#include "hud/UiText.h"
#include "core/ListRules.h"
#include "fusionui/screens/Inventory.h"
#include "fusionui/screens/InventoryModals.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <string>
#include <vector>

namespace fusionhud::repair {
    struct ServiceList {
        fusionui::screens::ListModel model;
        std::string search;
        std::size_t page{};
        lists::Order order;
        int source{-1}, tab{};
        bool damagedOnly{}, sortCondition{}, cycleSort{};
        bool confirmLeave{}, confirmAll{}, switchOnLeave{};
        int confirmSelected{};
        std::vector<bool> pending;
        std::uint64_t revision{};
    };
    struct Stat { std::string label, before, after, icon; bool isValue{}; };
    struct Row {
        std::string name;
        float condition{};
        bool repairable{true};
        std::string value;  // replaces the percentage
        float after{1.0F};  // confirm: the condition this repair leaves
        std::vector<fusionui::screens::ConfirmComponent> costs;
        float threshold{};
        std::string balance, effect;
        bool insufficient{};
        std::vector<Stat> stats;
        std::string price;
        lists::Stats numbers;
        std::string iconKey;
        int category{};
        int iconKind{};
        fusionui::screens::Item item;
    };
    struct Frame {
        std::uint64_t revision{};
        std::string title, help, notice;
        std::vector<Row> rows;
        bool service{}, checkout{}, barter{}, locks{};
        std::string onlyDamaged, showFull, allPattern;
        std::string adjustmentLabel, barterLabel, alternateLabel;
        int adjustmentPercent{};
        std::array<std::string, 4> tabs;
        std::string beforeLabel, afterLabel, currencyIcon, costLabel;
        std::string serviceLabel, vendorName, caps, weight, serviceSkill, repairAllLabel;
        bool confirm{};  // the repair confirm for one item; its rows are the ways to repair it
        float before{1.0F};
        float conditionThreshold{};
        int kitCount{-1};  // the REPAIR KIT (n) hint; < 0 hides it
    };

    // The row's value text: "73%" (above 100 % is overcharged); a non-finite condition reads as full.
    inline std::string Percent(float condition) {
        const float clamped = std::isfinite(condition) ? std::clamp(condition, 0.0F, 2.0F) : 1.0F;
        return std::format("{}%", static_cast<int>(std::lround(clamped * 100.0F)));
    }

    // How full the row's bar is, 0..1; a negative condition has no bar (-1).
    inline float BarFill(float condition) {
        if (std::isfinite(condition) && condition < 0.0F) return -1.0F;
        return std::isfinite(condition) ? std::clamp(condition, 0.0F, 1.0F) : 1.0F;
    }

    inline std::string Value(const Row& row) { return row.value.empty() ? (row.condition < 0.0F ? std::string{} : Percent(row.condition)) : row.value; }

    inline std::string Status(const Frame& frame, int focused) {
        if (!frame.notice.empty()) return frame.notice;
        if (focused >= 0 && static_cast<std::size_t>(focused) < frame.rows.size() && frame.rows[static_cast<std::size_t>(focused)].condition >= 0.0F) {
            const auto percent = Percent(frame.rows[static_cast<std::size_t>(focused)].condition);
            return std::vformat(fusionhud::i18n::Text("$FusionHUD_PercentCondition", "{} CONDITION"), std::make_format_args(percent));
        }
        return frame.help;
    }

    // Accepting acts only on a repairable row of the frame; the provider refuses anything stale.
    inline bool CanRepair(const Frame& frame, int row) {
        return row >= 0 && static_cast<std::size_t>(row) < frame.rows.size() && frame.rows[static_cast<std::size_t>(row)].repairable;
    }

    // "$REPAIR_KIT_NUM" with the player's kits; empty without the hint.
    inline std::string KitHint(const Frame& frame) {
        if (frame.kitCount < 0) return {};
        return std::vformat(fusionhud::i18n::Text("$FusionHUD_RepairKitCount", "Repair Kit ({})"), std::make_format_args(frame.kitCount));
    }

    inline std::vector<fusionui::screens::RepairOption> Options(const Frame& frame) {
        std::vector<fusionui::screens::RepairOption> options;
        for (const auto& row : frame.rows)
            options.push_back({.label = row.name, .target = row.value.empty() ? Percent(row.after) : row.value, .after = row.after,
                               .enabled = row.repairable, .components = row.costs});
        return options;
    }
}
