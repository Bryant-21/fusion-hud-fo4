#pragma once
// [WeaponCondition] sStyle = "weapon": the equipped weapon's side render as its condition meter.
#include "styles/BarDirection.h"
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
        // Scaled from the box's own corners: the fo76 stage maps points near the origin to (0, 0).
        const ImVec2 a = to(x0, y0), b = to(x1, y1);
        const float sx = (b.x - a.x) / (x1 - x0), sy = (b.y - a.y) / (y1 - y0);
        const auto cover = fusionui::core::iconruns::Rasterize(runs, fit->x0, fit->y0, a.x + sx * (fit->left - x0), a.y + sy * (fit->top - y0),
                                                               sx * fit->unit, sy * fit->unit);
        if (lit == drained || condition >= 1) return fusionui::core::iconruns::DrawCoverage(list, cover, lit);
        const bool fromRight = fusionui::styles::bars::g_weaponEnd == conditionfill::End::Right;
        const float split = std::round(a.x + sx * (hud::ConditionSplit(fit->left, fit->right, fromRight ? 1 - condition : condition) - x0));
        const ImVec2 top{static_cast<float>(cover.x0), static_cast<float>(cover.y0)};
        const ImVec2 bottom{static_cast<float>(cover.x0 + cover.width), static_cast<float>(cover.y0 + cover.height)};
        list->PushClipRect(top, {split, bottom.y}, true);
        fusionui::core::iconruns::DrawCoverage(list, cover, fromRight ? drained : lit);
        list->PopClipRect();
        list->PushClipRect({split, top.y}, bottom, true);
        fusionui::core::iconruns::DrawCoverage(list, cover, fromRight ? lit : drained);
        list->PopClipRect();
    }

    // The drained part: the same art darkened, at the ink's alpha.
    inline ImU32 Drained(ImU32 ink) {
        const auto dim = [&](int shift) { return static_cast<ImU32>(static_cast<float>((ink >> shift) & 0xFF) * 0.3F) << shift; };
        return dim(IM_COL32_R_SHIFT) | dim(IM_COL32_G_SHIFT) | dim(IM_COL32_B_SHIFT) | (ink & IM_COL32_A_MASK);
    }
}
