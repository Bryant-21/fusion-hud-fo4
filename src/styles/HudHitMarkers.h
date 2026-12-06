#pragma once
#include "styles/HudWidgets.h"
#include "fusionhud/HudExtras.h"
#include "core/HudAnim.h"
#include "hud/UiText.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace fusionui::styles::hudDraw {
    // One game's hit, critical and kill markers about `centre`, `unit` px per 1080p stage unit (docs/status/hit-markers.md):
    // hits in `ink`, kills and criticals in `accent`. Starfield's are its HitKillIndicator;
    // the rest are designed in each game's look.
    inline void HitMarker(ImDrawList* list, ImVec2 centre, float unit, core::hud::HitMarkerStyle style,
                          const core::hud::HitAges& ages, ImU32 ink, ImU32 accent, float alpha, ImFont* font) {
        using namespace core::hud;
        constexpr float kDiag = std::numbers::sqrt2_v<float> / 2;
        const auto at = [&](float x, float y) { return ImVec2{centre.x + x * unit, centre.y + y * unit}; };
        const auto stroke = [&](float width) { return std::max(1.0F, width * unit); };
        const auto line = [&](float x0, float y0, float x1, float y1, ImU32 color, float width) {
            list->AddLine(at(x0, y0), at(x1, y1), color, stroke(width));
        };
        // Four segments on the diagonals from `inner` to `outer` units out.
        const auto diagonals = [&](float inner, float outer, ImU32 color, float width) {
            for (const float sx : {-1.0F, 1.0F})
                for (const float sy : {-1.0F, 1.0F})
                    line(sx * kDiag * inner, sy * kDiag * inner, sx * kDiag * outer, sy * kDiag * outer, color, width);
        };
        const auto axes = [&](float inner, float outer, ImU32 color, float width) {
            for (const auto [x, y] : {std::pair{1.0F, 0.0F}, {-1.0F, 0.0F}, {0.0F, 1.0F}, {0.0F, -1.0F}})
                line(x * inner, y * inner, x * outer, y * outer, color, width);
        };
        const bool critHit = ages.critical && ages.hit >= 0;
        const auto hit = HitMark(ages.hit);
        const auto crit = CritMark(ages.crit);
        const auto kill = KillMark(ages.kill);

        switch (style) {
        case HitMarkerStyle::Fallout76: {
            // HitIndicator_260's dashes: a solid core inside a GlowFilter that cools from #ff5f3d to #ff0000. A critical
            // sends an outer set out faster than them, a kill springs a small X in; all red.
            // The glow: widening strokes, fainter outward, out to blur/2 past the dash on every side (past its ends too, or each
            // dash sits in a square smear). The core is solid, never the HUD tint: a tinted highlight turned each dash half green.
            const auto glowDashes = [&](float radius, float length, float thickness, float a, ImU32 core, ImU32 glow, float blur, float strength) {
                if (a <= 0) return;
                for (int g = 6; g >= 1; --g) {
                    const float k = static_cast<float>(g) / 6;
                    diagonals(radius - length / 2 - blur * k / 2, radius + length / 2 + blur * k / 2,
                              Fade(glow, alpha * a * std::min(1.0F, strength * 0.09F * (1.0F - k * 0.8F))), thickness + blur * k);
                }
                diagonals(radius - length / 2, radius + length / 2, Fade(core, alpha * a), thickness);
            };
            constexpr ImU32 kOrange = IM_COL32(245, 98, 69, 255), kRed = IM_COL32(255, 0, 0, 255);
            const auto pose = HitMarkerPose(ages.hit);
            const ImU32 glow = IM_COL32(pose.glowColor >> 16, (pose.glowColor >> 8) & 0xff, pose.glowColor & 0xff, 255);
            glowDashes(pose.radius, pose.length, pose.thickness, pose.alpha, kOrange, glow, pose.glowBlur, pose.glowStrength);
            // The critical's outer set leaves with the hit's dashes and outruns them (24 -> 100 units in 0.3 s; the hit's reach 62 at 0.2 s).
            if (ages.crit >= 0) glowDashes(24.0F + 76.0F * EaseOut(ages.crit / 0.3F), 14.0F, 4.0F, crit.alpha, kOrange, kRed, 12.0F, 1.5F);
            if (kill.alpha > 0) {
                // A small X inside the hit's spread: it springs in with a slight overshoot (a damped spring, 26 -> 16 units), its
                // glow tightening as it lands, then drifts out as it fades.
                const float settle = 1.0F - std::exp(-30.0F * ages.kill) * std::cos(40.0F * ages.kill);
                glowDashes(26.0F - 10.0F * settle + 3.0F * (1.0F - kill.alpha), 11.0F, 3.0F, kill.alpha, kOrange, kRed,
                           8.0F + 10.0F * std::clamp(1.0F - ages.kill / 0.15F, 0.0F, 1.0F), 2.0F);
            }
            break;
        }
        case HitMarkerStyle::Fallout4:
            // The FO4 style's diagonal ticks; a critical sends ticks out along the axes, a kill closes them into a heavier X.
            if (hit.alpha > 0) diagonals(18.0F + 4.0F * hit.travel, 30.0F + 4.0F * hit.travel, Fade(critHit ? accent : ink, alpha * hit.alpha), 3);
            if (crit.alpha > 0) {
                const float r = 22.0F + 18.0F * EaseOut(ages.crit / 0.3F);  // flies out past the hit's ticks
                axes(r, r + 10.0F, Fade(accent, alpha * crit.alpha), 3);
            }
            if (kill.alpha > 0) diagonals(10.0F + 8.0F * (1.0F - kill.travel), 34.0F + 8.0F * (1.0F - kill.travel), Fade(accent, alpha * kill.alpha), 4);
            break;
        case HitMarkerStyle::PipBoy:
        {
            // A tight X along the reticle's own arms; a critical sends four small triangles out along the diagonals, a kill closes a
            // pair of triangles in from the sides.
            // A filled triangle along unit direction (dx, dy): tip `tip` units out, `length` long, pointing in or out.
            const auto triangle = [&](float dx, float dy, float tip, float length, float halfWidth, bool inward, ImU32 color) {
                const float base = tip + (inward ? length : -length);
                list->AddTriangleFilled(at(dx * tip, dy * tip), at(dx * base - dy * halfWidth, dy * base + dx * halfWidth),
                                        at(dx * base + dy * halfWidth, dy * base - dx * halfWidth), color);
            };
            if (hit.alpha > 0) {
                // A tight X on the lines of the reticle's > < arms (fnv.crosshair.standard: 13 x 9.3 of its 100-unit box,
                // about 36 degrees), just past their tips (~10 units out at 42 px), easing a little further out.
                constexpr float kArmX = 0.813F, kArmY = 0.582F;
                const float r0 = 12.0F + 3.0F * hit.travel, r1 = 19.0F + 3.0F * hit.travel;
                for (const float sx : {-1.0F, 1.0F})
                    for (const float sy : {-1.0F, 1.0F})
                        line(sx * kArmX * r0, sy * kArmY * r0, sx * kArmX * r1, sy * kArmY * r1, Fade(critHit ? accent : ink, alpha * hit.alpha), 2.5F);
            }
            if (crit.alpha > 0) {
                const float tip = 22.0F + 14.0F * EaseOut(ages.crit / 0.45F);
                for (const float sx : {-1.0F, 1.0F})
                    for (const float sy : {-1.0F, 1.0F}) triangle(sx * kDiag, sy * kDiag, tip, 7.0F, 4.0F, false, Fade(accent, alpha * crit.alpha));
            }
            if (kill.alpha > 0)
                for (const float sx : {-1.0F, 1.0F})
                    triangle(sx, 0, 18.0F + 12.0F * (1.0F - kill.travel), 10.0F, 6.0F, true, Fade(accent, alpha * kill.alpha));
            break;
        }
        case HitMarkerStyle::Skyrim:
            // Fine lines like Skyrim's crosshair: small diagonal ticks; a critical flashes a thin diamond, a kill a ring that
            // tightens.
            if (hit.alpha > 0) diagonals(10.0F + 4.0F * hit.travel, 16.0F + 4.0F * hit.travel, Fade(critHit ? accent : ink, alpha * hit.alpha), 1.5F);
            if (crit.alpha > 0) {
                const float r = 24.0F - 6.0F * crit.travel;
                const ImVec2 diamond[] = {at(0, -r), at(r, 0), at(0, r), at(-r, 0)};
                list->AddPolyline(diamond, 4, Fade(accent, alpha * crit.alpha), ImDrawFlags_Closed, stroke(1.5F));
            }
            if (kill.alpha > 0)
                list->AddCircle(centre, (16.0F + 10.0F * (1.0F - kill.travel)) * unit, Fade(accent, alpha * kill.alpha), 48, stroke(1.5F));
            break;
        case HitMarkerStyle::Starfield: {
            // HitKillIndicator: the T dashes, the centre ticks and (standard hits) the outer dashes; KillIndicator's X; CritBanner.
            const auto pose = StarfieldHit(ages.hit, ages.heavy);
            const auto dashes = [&](float base, float scale, float a) {
                if (a <= 0) return;
                for (const float sx : {-1.0F, 1.0F})
                    for (const float sy : {-1.0F, 1.0F}) {
                        const float dx = sx * kDiag, dy = sy * kDiag, tip = base + 16.9F * scale;
                        line(dx * base, dy * base, dx * (base + 12 * scale), dy * (base + 12 * scale), Fade(ink, alpha * a), 3);
                        line(dx * tip - dy * 2.85F, dy * tip + dx * 2.85F, dx * tip + dy * 2.85F, dy * tip - dx * 2.85F, Fade(ink, alpha * a), 3);
                    }
            };
            dashes(pose.dashRadius, pose.dashScale, pose.dashAlpha);
            dashes(pose.echoRadius, 0.25F, pose.echoAlpha);
            if (pose.crossAlpha > 0) axes(2.9F * pose.crossScale, 5.9F * pose.crossScale, Fade(ink, alpha * pose.crossAlpha), 1);
            if (const float a = StarfieldKillAlpha(ages.kill); a > 0) diagonals(8.5F, 21.0F, Fade(accent, alpha * a), 1);
            if (const auto banner = StarfieldCrit(ages.crit); banner.barAlpha > 0 || banner.textAlpha > 0) {
                list->AddRectFilled(at(44.8F, -15.05F), at(44.8F + 43.1F * banner.barWidth, 16.95F), Fade(accent, alpha * banner.barAlpha));
                if (font) list->AddText(font, 16.0F * unit, at(banner.textX + 1.9F, -7.0F), Fade(IM_COL32_BLACK, alpha * banner.textAlpha), fusionhud::i18n::Text("$CRIT", "CRIT").c_str());
            }
            break;
        }
        default:
            break;
        }
    }

    // The HUD style's game when the setting is Default.
    inline core::hud::HitMarkerStyle HitMarkerFor(int setting) {
        using core::hud::HitMarkerStyle;
        if (setting > 0) return static_cast<HitMarkerStyle>(setting);
        switch (modern::theme::CurrentAppearance().family) {
        case modern::theme::Family::Fallout4: return HitMarkerStyle::Fallout4;
        case modern::theme::Family::Fallout3:
        case modern::theme::Family::NewVegas: return HitMarkerStyle::PipBoy;
        case modern::theme::Family::Skyrim: return HitMarkerStyle::Skyrim;
        case modern::theme::Family::Starfield: return HitMarkerStyle::Starfield;
        default: return HitMarkerStyle::Fallout76;
        }
    }

    // The hit markers over the crosshair, from the player's hit, kill and critical clocks.
    inline void HitMarkers(const Crosshair& crosshair, const Palette& palette, float alpha) {
        const auto style = HitMarkerFor(crosshair.hitStyle);
        Anchor(Edge::Center);
        // Every game's hit, critical and kill markers are red (user call 11-07), never the HUD colour.
        // Stage units are 1.5 px of this 720-line canvas.
        HitMarker(kit::Canvas(), At(640, 360), Px(1 / 1.5F), style,
                  {crosshair.strikeAge, crosshair.killAge, crosshair.critAge, crosshair.heavy, crosshair.critical}, palette.hostile,
                  palette.hostile, alpha, Font(true));
    }
}
