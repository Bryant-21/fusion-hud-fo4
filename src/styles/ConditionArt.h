#pragma once
// [WeaponCondition] sStyle = "weapon": the equipped weapon's side render as its condition meter.
#include "fusionhud/Hud.h"
#include "core/IconRuns.h"

#include <cmath>

namespace fusionhud::conditionart {
    using fusionui::screens::hud::IconRun;

    // The art fitted into the bar's box (style units): lit in `lit` up to the condition, `drained` past it, split on a
    // whole screen pixel so the edge is a hard cut. `to` maps style units to screen points.
    template <class ToScreen>
    void Draw(ImDrawList* list, const std::vector<IconRun>& runs, float x0, float y0, float x1, float y1, float condition, ImU32 lit,
              ImU32 drained, ToScreen to) {
        namespace hud = fusionui::screens::hud;
        const auto fit = hud::FitConditionArt(runs, x0, y0, x1, y1);
        if (!fit) return;
        const ImVec2 origin = to(0.0F, 0.0F), unit = to(1.0F, 1.0F);
        const float sx = unit.x - origin.x, sy = unit.y - origin.y;
        const auto cover = fusionui::core::iconruns::Rasterize(runs, fit->x0, fit->y0, origin.x + sx * fit->left, origin.y + sy * fit->top,
                                                               sx * fit->unit, sy * fit->unit);
        if (lit == drained) return fusionui::core::iconruns::DrawCoverage(list, cover, lit);
        const float split = std::round(origin.x + sx * hud::ConditionSplit(fit->left, fit->right, condition));
        const ImVec2 top{static_cast<float>(cover.x0), static_cast<float>(cover.y0)};
        const ImVec2 bottom{static_cast<float>(cover.x0 + cover.width), static_cast<float>(cover.y0 + cover.height)};
        list->PushClipRect(top, {split, bottom.y}, true);
        fusionui::core::iconruns::DrawCoverage(list, cover, lit);
        list->PopClipRect();
        list->PushClipRect({split, top.y}, bottom, true);
        fusionui::core::iconruns::DrawCoverage(list, cover, drained);
        list->PopClipRect();
    }

    // The drained part: the same art darkened, at the ink's alpha.
    inline ImU32 Drained(ImU32 ink) {
        const auto dim = [&](int shift) { return static_cast<ImU32>(static_cast<float>((ink >> shift) & 0xFF) * 0.3F) << shift; };
        return dim(IM_COL32_R_SHIFT) | dim(IM_COL32_G_SHIFT) | dim(IM_COL32_B_SHIFT) | (ink & IM_COL32_A_MASK);
    }
}
