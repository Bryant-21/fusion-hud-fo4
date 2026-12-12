#include "fusionhud/HudExtras.h"

#include <imgui.h>

namespace fusionui::screens::hud {
    void EdgeHitFlash(const std::array<float, 4>& strength, const Palette& palette, float alpha) {
        auto* list = ImGui::GetBackgroundDrawList();
        const auto size = ImGui::GetIO().DisplaySize;
        const float depth = size.y * 0.14F;
        const auto ink = [&](float s) {
            const auto a = static_cast<float>(WarningInk(palette) >> IM_COL32_A_SHIFT) * std::clamp(s * alpha * 0.65F, 0.0F, 1.0F);
            return (WarningInk(palette) & ~IM_COL32_A_MASK) | static_cast<ImU32>(a) << IM_COL32_A_SHIFT;
        };
        const ImU32 clear = WarningInk(palette) & ~IM_COL32_A_MASK;
        if (const auto c = ink(strength[0]); strength[0] > 0) list->AddRectFilledMultiColor({0, 0}, {size.x, depth}, c, c, clear, clear);
        if (const auto c = ink(strength[1]); strength[1] > 0) list->AddRectFilledMultiColor({size.x - depth, 0}, size, clear, c, c, clear);
        if (const auto c = ink(strength[2]); strength[2] > 0) list->AddRectFilledMultiColor({0, size.y - depth}, size, clear, clear, c, c);
        if (const auto c = ink(strength[3]); strength[3] > 0) list->AddRectFilledMultiColor({0, 0}, {depth, size.y}, c, clear, clear, c);
    }
}
