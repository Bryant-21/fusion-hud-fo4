#pragma once
#include "fusionhud/Hud.h"
#include "hud/Settings.h"

namespace fusionui::styles {
    struct ConditionPresentation {
        bool bar, image, icon, text, equipped, swap;
        std::string percent;

        ConditionPresentation(const screens::hud::Right& right, bool defaultIcon, bool defaultText) {
            const auto mode = screens::hud::ConditionShown(right);
            image = mode == screens::hud::ConditionDisplay::Weapon &&
                    (right.leftCondition < 0 || !right.leftConditionArt.empty());
            bar = right.condition >= 0 && !image;
            const auto settings = fusionhud::settings::Effective();
            swap = settings->GetBool("WeaponCondition", "bSwapSides", false);
            if (bar && settings->GetBool("WeaponCondition", "bShowPercent", false)) {
                const auto format = [](float value) { return std::format("{:.0f}%", value * 100); };
                if (right.leftCondition >= 0) percent = format(right.leftCondition) + " / ";
                percent += format(right.condition);
            }
            equipped = settings->GetBool("Status", "bShowEquippedWeapon", false);
            const auto label = settings->GetString("WeaponCondition", "sLabel", "style");
            icon = bar && (label == "icon" || label == "both" || (label == "style" && defaultIcon));
            text = bar && (label == "text" || label == "both" || (label == "style" && defaultText));
        }

        float Opacity(const screens::hud::Right& right, float condition, float ammo) const {
            return equipped && right.ammo ? std::max(condition, ammo) : condition;
        }

        void Draw(const screens::hud::Right& right, float x, float width, float top, float bottom, auto draw) const {
            if (!image) return;
            const auto render = [&](const auto& art, float value, float end, float w) {
                draw(art, value, screens::hud::ArtEndingAt(art, end - w, top, end, bottom), top, end, bottom);
            };
            if (right.leftCondition < 0) return render(right.conditionArt, right.condition, x, width);
            const float half = (width - 4) / 2;
            render(right.leftConditionArt, right.leftCondition, x - half - 4, half);
            render(right.conditionArt, right.condition, x, half);
        }
    };
}
