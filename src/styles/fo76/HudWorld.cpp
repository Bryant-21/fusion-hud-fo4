#include "styles/fo76/HudExtras.h"
#include "core/HudAnim.h"
#include "core/Crosshairs.h"
#include "fusionui/modern/Theme.h"
#include "styles/fo76/HudWidgets.h"
#include "styles/HudCrosshair.h"
#include "core/HudStyles.h"

#include <cmath>
#include <format>

namespace fusionui::fo76::hud {
    namespace {
        using namespace draw;
        using fo4::hud::Anchor;
        using fo4::hud::Edge;

        constexpr ImU32 kBlack = IM_COL32(0, 0, 0, 255);
        constexpr DropShadow kNumberShadow{kBlack, 45.0F, 2.0F, 4.0F, 1.0F};

        void Diamond(float cx, float cy, float hw, float hh, ImU32 color) {
            fo4::Canvas()->AddQuadFilled(fo4::Stage(cx, cy - hh), fo4::Stage(cx + hw, cy), fo4::Stage(cx, cy + hh), fo4::Stage(cx - hw, cy), color);
        }
    }

    void DamageNumbers(std::span<const DamageNumber> numbers, float alpha) {
        Anchor(Edge::Left);
        for (const auto& number : numbers) {
            const auto pose = core::hud::DamageNumberPose(number.age, number.crit);
            if (pose.alpha <= 0) continue;
            // Sizes from DamageNumber_536 (32), DamageNumberCrit_534 (40) and the resisted variant (27 at 1.092); their
            // cream, gold and blue give way to the HUD colour, as in every style.
            const float size = number.crit ? 40.0F : number.resisted ? 27.0F * 1.092F : 32.0F;
            const float cap = size * kCapEm * pose.scale;
            const auto color = core::hud::styles::DamageNumberInk(number.base ? number.base : theme::Hud(theme::kFo76DefaultHud), number.crit, number.resisted);
            Caps(number.at.x, number.at.y + 2 - cap / 2, cap, std::to_string(number.value), Fade(color, alpha * pose.alpha), false, Align::Center,
                 0.0F, {&kNumberShadow});
        }
    }

    void Nameplates(std::span<const Nameplate> plates, const Palette& palette, float alpha) {
        Anchor(Edge::Left);
        for (const auto& plate : plates) {
            const float s = plate.scale, ox = plate.at.x;
            const float oy = plate.at.y - (plate.expanded ? 53.0F : 12.0F);  // bar bottom; the gap does not scale
            const auto X = [&](float dx) { return ox + dx * s; };
            const auto Y = [&](float dy) { return oy + dy * s; };
            const bool hostile = plate.disposition == Disposition::Hostile;
            const auto color = plate.color ? plate.color : hostile ? palette.hostile
                                                       : plate.disposition == Disposition::Friendly ? Tint(palette.friendly, palette) : palette.hud;
            const auto tint = Fade(color, alpha);
            // Bar (EnemyHealthMeter): 315 x 16, #181c1d at 45% inside an opaque black edge, fill inset 4.
            constexpr float L = -157, R = 157, T = -15;
            Panel(X(L), Y(T), X(R), Y(0), Fade(kTrack, alpha), Fade(kBlack, alpha));
            const float inner0 = L + 4, inner1 = R - 4;
            const float health = std::clamp(plate.health, 0.0F, 1.0F);
            if (plate.trail > health)
                Box(X(inner0), Y(T + 4), X(inner0 + (inner1 - inner0) * std::min(plate.trail, 1.0F)), Y(T + 11), Fade(Mix(color, IM_COL32(60, 40, 60, 255), 0.6F), alpha));
            if (health > 0) Fill(X(inner0), Y(T + 4), X(inner0 + (inner1 - inner0) * health), Y(T + 11), color, alpha);
            if (plate.level >= 0) {
                // LevelText_mc: #FFFFCB under a colour transform per disposition.
                const ImU32 box = hostile ? IM_COL32(245, 117, 93, 255) : plate.disposition == Disposition::Friendly ? Tint(IM_COL32(247, 204, 93, 255), palette)
                                                                                                                    : Tint(IM_COL32(255, 255, 203, 255), palette);
                Box(X(L + 10), Y(T - 33), X(L + 41), Y(T - 8), Fade(plate.color ? plate.color : box, alpha));
                // Roboto Condensed Bold, the nearest face we ship to Futura Condensed Bold.
                Caps(X(L + 26), Y(T - 27), 15 * s, std::to_string(plate.level), Fade(kInk, alpha), true, Align::Center);
            }
            if (plate.legendary) Icon("hud.enemy.legendary", X(L + 25.5F), Y(T - 48.5F), 30 * s, color, alpha, kDrop);
            const auto name = Upper(plate.name);
            constexpr float kField0 = L + 53, kField1 = R - 55, kCap = 17;
            const float full = CapsWidth(kCap, name, true), field = kField1 - kField0;
            const float cap = full > field ? kCap * field / full : kCap;
            const float width = CapsWidth(cap, name, true);
            const float nameX = full > field ? kField0 : (kField0 + kField1 - width) / 2;
            Caps(X(nameX), Y(T - 28 - (kCap - cap) * 0.67F), cap * s, name, tint, true, Align::Left, 0.0F, kDrop);
            float x = nameX + width + 14;
            for (int i = 0; i < plate.stars; ++i, x += 22) Icon("legendary.star", X(x + 6.5F), Y(T - 21.5F), 18 * s, color, alpha, kDrop);
            if (const auto icon = EncounterIcon(plate.encounter, plate.encounterLevel); !icon.empty())
                Icon(icon, X(x + 25), Y(T - 26.5F), 52 * s, color, alpha, kDrop);
            float dot = 180;
            for (const auto& key : plate.dots) {
                Icon(key, X(dot + 10), Y(T + 7.5F), 20 * s, color, alpha, kDrop);
                dot += 24;
            }
            if (plate.expanded) DetailsRow(ox, oy, s, plate.healthText, plate.resistances, color, alpha);
        }
    }

    void WorldMarkers(std::span<const WorldMarker> markers, const Palette& palette, float alpha) {
        Anchor(Edge::Left);
        // HUDFloatingTargetObjectiveTitle: $MAIN_Font_Bold 16 (cap 11.4) with a hard copy, wrapping at 364.
        constexpr float kCap = 11.4F, kLine = 19, kWrap = 364;
        for (const auto& marker : markers) {
            const float a = alpha * marker.alpha, x = marker.at.x, y = marker.at.y;
            const auto tint = palette.hud;
            const auto dark = Fade(IM_COL32(8, 18, 38, 230), a);
            const auto ring = Fade(Mix(tint, IM_COL32(70, 90, 100, 255), 0.55F), a);
            const bool quest = marker.kind == MarkerKind::QuestMain || marker.kind == MarkerKind::Quest || marker.kind == MarkerKind::SharedQuest;
            // Every quest target takes the pulsing square (the diamond is an event's), FO4's side quests too.
            const bool square = marker.kind == MarkerKind::QuestMain || marker.kind == MarkerKind::Quest;
            const float iconCy = square ? y - 14.5F : y - 15;
            if (quest && marker.pulseAge >= 0) {
                const auto pulse = core::hud::MarkerPulse(marker.pulseAge);
                const float half = 22.0F * pulse.scale;
                const auto glow = Fade(tint, a * pulse.alpha * 0.5F);
                fo4::Canvas()->AddRect(fo4::Stage(x - half, iconCy - half), fo4::Stage(x + half, iconCy + half), glow, 0, 0, fo4::Px(2));
            }
            float iconRight = x;
            switch (marker.kind) {
            case MarkerKind::QuestMain:
            case MarkerKind::Quest: {
                const float cy = iconCy;
                Box(x - 9, cy - 9, x + 8, cy + 8, dark);
                Box(x - 7, cy - 7, x + 6, cy + 6, ring);
                Box(x - 5, cy - 5, x + 4, cy + 4, dark);
                Box(x - 4, cy - 4, x + 3, cy + 3, Fade(Mix(tint, IM_COL32(60, 80, 90, 255), 0.35F), a));
                iconRight = x + 8;
                break;
            }
            case MarkerKind::SharedQuest: Icon("compass.quest.shared", x, iconCy, 26, tint, a, kDrop); iconRight = x + 12; break;
            case MarkerKind::Target: Diamond(x, y - 9, 5.5F, 8.5F, Fade(palette.hostile, a)); break;
            case MarkerKind::Recon: Diamond(x, y - 9, 5.5F, 8.5F, Fade(tint, a)); break;
            case MarkerKind::Icon: Icon(marker.icon, x, y - 18, 34, tint, a, kDrop); break;
            case MarkerKind::Briefcase: Icon("compass.briefcase", x, y - 18, 34, tint, a, kDrop); break;
            case MarkerKind::Terminal: Icon("compass.terminal", x, y - 18, 34, tint, a, kDrop); break;
            case MarkerKind::Alert: Icon("hud.quest", x, y - 18, 34, palette.hostile, a, kDrop); break;
            case MarkerKind::QuestDistance: Icon("compass.quest.distance", x, iconCy, 26, tint, a, kDrop); iconRight = x + 12; break;
            // The quest NPC diamond is slim (about 2:3), unlike the square-cut compass art.
            case MarkerKind::QuestNPC: Diamond(x, iconCy, 6.0F, 9.5F, Fade(tint, a)); iconRight = x + 6; break;
            }
            if (marker.label.empty() || !(quest || marker.kind == MarkerKind::QuestNPC)) continue;
            const auto lines = Wrap(marker.label, kCap, kWrap, true, 7);
            float top = iconCy - kCap / 2 - kLine * static_cast<float>(lines.size() - 1) / 2;
            for (const auto& line : lines) {
                Caps(iconRight + 19, top, kCap, line, Fade(tint, a), true, Align::Left, 0.0F, {&kHard});
                top += kLine;
            }
        }
    }

    void CrosshairGroup(const Crosshair& crosshair, const Palette& palette, float alpha) {
        Anchor(Edge::Center);
        const auto color = crosshair.hostile ? palette.hostile : palette.hud;
        const auto parts = styles::hudDraw::OwnParts(crosshair, styles::hudDraw::ReticleNow(crosshair));
        const auto centre = fo4::Stage(960, 540);
        const float unit = fo4::Px(1.0F);
        // A soft ~40% black edge 3 px down-right, not the HUD text kGlow.
        ShadowLayers(kShadow, alpha, [&](ImVec2 offset, ImU32 tint) {
            styles::hudDraw::ReticleParts(fo4::Canvas(), {centre.x + offset.x, centre.y + offset.y}, unit, parts, tint);
        });
        styles::hudDraw::ReticleParts(fo4::Canvas(), centre, unit, parts, Fade(color, alpha * 0.85F));
        const auto own = [](const core::hud::ReticleLayer&, ImU32, const core::hud::ReticleFrame&) { return true; };
        styles::hudDraw::ReticlePictures(crosshair, palette, alpha, 80 / 1.5F, "", "", "", "", own, [](float fade) {
            return [fade](auto&& paint) { ShadowLayers(kShadow, fade, paint); };
        });
    }

    void ExplosiveWarnings(std::span<const ExplosiveWarning> warnings, const Palette& palette, float alpha) {
        Anchor(Edge::Center);
        (void)palette;
        // ExplosiveIndicator: chevron (shape 609, #F56245) at radius 158 pointing away from the centre,
        // the explosive's icon at radius 134 (kept upright) with a hard copy, pulsing every 28 frames.
        constexpr float cx = 960, cy = 540;
        const ImU32 kRed = colorblind::Recolor(colorblind::Role::Hostile, IM_COL32(245, 98, 69, 255));
        auto* list = fo4::Canvas();
        for (const auto& warning : warnings) {
            const float a = alpha * warning.alpha, sn = std::sin(warning.bearing), cs = std::cos(warning.bearing);
            const auto at = [&](float along, float across) {
                return ImVec2{cx + sn * along + cs * across, cy - cs * along + sn * across};
            };
            const auto stage = [&](float along, float across) { const auto p = at(along, across); return fo4::Stage(p.x, p.y); };
            const ImVec2 chevron[] = {stage(158.9F, 0), stage(153.35F, -5.55F), stage(154.75F, -6.95F), stage(161.7F, 0), stage(154.8F, 7), stage(153.35F, 5.6F)};
            list->AddConcavePolyFilled(chevron, 6, Fade(kRed, a));
            const auto icon = at(134, 0);
            const char* key = warning.kind == Explosive::Mine ? "hud.explosive.mine" : warning.kind == Explosive::Car ? "hud.explosive.car" : "hud.explosive.grenade";
            Icon(key, icon.x, icon.y, 30 * core::hud::ExplosivePulse(warning.age), kRed, a, {&kHard});
        }
    }

    void DpadPopupGroup(const DpadPopup& popup, const Palette& palette, float alpha) {
        Anchor(Edge::Left);
        const float a = alpha * popup.alpha;
        constexpr float kHalf = 8, kStep = 19, cx = 92, cy = 936;
        constexpr std::array<std::pair<float, float>, 4> arms{{{0, -1}, {1, 0}, {0, 1}, {-1, 0}}};
        const auto cell = [&](float x, float y, bool lit) {
            if (lit) return Box(x - kHalf, y - kHalf, x + kHalf, y + kHalf, Fade(palette.hud, a));
            Panel(x - kHalf, y - kHalf, x + kHalf, y + kHalf, Fade(kBlack, a * 0.35F), Fade(palette.hud, a * 0.6F));
        };
        cell(cx, cy, false);
        for (std::size_t i = 0; i < arms.size(); ++i)
            cell(cx + arms[i].first * kStep, cy + arms[i].second * kStep, i == static_cast<std::size_t>(popup.pressed));
        Caps(cx + 2 * kStep + 16, cy - 8, 17, popup.label, Fade(palette.hud, a), false, Align::Left, 0.0F, kGlowHalo);
    }
}
