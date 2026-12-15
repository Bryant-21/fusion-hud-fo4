#pragma once
#include "fusionhud/Hud.h"

#include <format>
#include <string>

namespace fusionui::styles {
    // What the condition row shows beside its meter; `iconByStyle` and `textByStyle` are the style's own look.
    struct ConditionPresentation {
        bool icon, text, swap;
        std::string percent;

        ConditionPresentation(const screens::hud::Right& right, bool iconByStyle, bool textByStyle) {
            using Label = screens::hud::ConditionLabel;
            const auto label = right.conditionLabel;
            icon = label == Label::Icon || label == Label::Both || (label == Label::Style && iconByStyle);
            text = label == Label::Text || label == Label::Both || (label == Label::Style && textByStyle);
            swap = right.conditionSwap;
            if (!right.conditionPercent) return;
            const auto format = [](float value) { return std::format("{:.0f}%", value * 100); };
            if (right.leftCondition >= 0) percent = format(right.leftCondition) + " / ";
            percent += format(right.condition);
        }
    };
}
