#pragma once
// A timed refusal holds, then fades out; an untimed message held back meanwhile shows after it.
#include "fusionhud/HudExtras.h"
#include "hud/UiText.h"

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fusionhud::workshop {
    struct RequiredMaterial {
        std::string name;
        std::uint32_t have{}, need{};
    };

    struct RefusalFacts {
        bool placeable = true;
        bool available = true;
        std::vector<std::string> missingPerks;
        std::vector<RequiredMaterial> materials;
        std::string budgetFull;  // the game's own line (sWorkshopCanBuildNoMore) while the budget is full
        std::string provider;
        bool placeFailed = false;
    };

    struct Refusal {
        std::string title, reason;  // reason lines split at '\n'; empty: nothing to tell the player
    };

    // "{1}", "{2}", ... in a translated line take the values in order.
    inline std::string Fill(std::string text, std::initializer_list<std::string_view> values) {
        int index = 1;
        for (const auto value : values) {
            const auto key = "{" + std::to_string(index++) + "}";
            if (const auto at = text.find(key); at != std::string::npos) text.replace(at, key.size(), value);
        }
        return text;
    }

    inline Refusal RefusalOf(const RefusalFacts& facts) {
        std::vector<std::string> lines;
        if (!facts.placeable) {
            lines.push_back(i18n::Text("$FusionHUD_UnsupportedBuildVariant", "This variant can't be placed."));
        } else {
            if (!facts.available) {
                std::string perks;
                for (const auto& perk : facts.missingPerks) perks += (perks.empty() ? "" : ", ") + perk;
                if (!perks.empty()) lines.push_back(Fill(i18n::Text("$FusionHUD_RefusalPerk", "Requires {1}"), {perks}));
                for (const auto& material : facts.materials)
                    if (material.have < material.need)
                        lines.push_back(Fill(i18n::Text("$FusionHUD_RefusalMaterial", "Requires {1} {2} (you have {3})"),
                                             {std::to_string(material.need), material.name, std::to_string(material.have)}));
                if (lines.empty()) lines.push_back(i18n::Text("$FusionHUD_RefusalConditions", "Its requirements aren't met."));
            }
            if (!facts.budgetFull.empty()) lines.push_back(facts.budgetFull);
            if (!facts.provider.empty()) lines.push_back(facts.provider);
            if (lines.empty() && facts.placeFailed) lines.push_back(i18n::Text("$FusionHUD_RefusalPlacement", "It can't be placed here."));
        }
        if (lines.empty()) return {};
        std::string reason;
        for (const auto& line : lines) reason += (reason.empty() ? "" : "\n") + line;
        return {i18n::Text("$FusionHUD_CannotBuild", "Cannot Build"), std::move(reason)};
    }

    inline constexpr std::int64_t kRefusalHoldMs = 3000, kRefusalFadeMs = 50 * 20;

    // The box's alpha `elapsedMs` after the refusal: held, then faded out straight.
    inline float RefusalAlpha(std::int64_t elapsedMs) {
        if (elapsedMs < kRefusalHoldMs) return 1.0F;
        return std::clamp(1.0F - static_cast<float>(elapsedMs - kRefusalHoldMs) / static_cast<float>(kRefusalFadeMs), 0.0F, 1.0F);
    }

    struct ShownMessage {
        std::string title, text;
        float alpha = 1.0F;
    };

    // The build menu covers the HUD's own message slot, so they show here.
    inline ShownMessage MessageShown(const Refusal& refusal, std::int64_t elapsedMs, const std::string& untimed,
                                     std::span<const fusionui::screens::hud::HudMessage> hud = {}) {
        const float alpha = refusal.reason.empty() ? 0.0F : RefusalAlpha(elapsedMs);
        if (alpha > 0) return {refusal.title, refusal.reason, alpha};
        ShownMessage shown{{}, untimed, untimed.empty() ? 0.0F : 1.0F};
        for (const auto& row : hud) {
            if (row.alpha <= 0 || row.text.empty()) continue;
            shown.text += (shown.text.empty() ? "" : "\n") + row.text;
            shown.alpha = std::max(shown.alpha, row.alpha);
        }
        return shown;
    }
}
