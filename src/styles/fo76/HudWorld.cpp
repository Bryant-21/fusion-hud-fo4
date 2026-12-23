#include "styles/fo76/HudExtras.h"
#include "core/Fo76Markers.h"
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
    }

    void DamageNumbers(std::span<const DamageNumber> numbers, float alpha) {
        Anchor(Edge::Left);
        for (const auto& number : numbers) {
            const auto pose = number.fade >= 0 ? core::hud::NumberPose{1.0F, number.fade} : core::hud::DamageNumberPose(number.age, number.crit);
            if (pose.alpha <= 0) continue;
            // Sizes 32, crit 40 and resisted 27 at 1.092; their cream, gold and blue give way to the HUD colour, as in every style.
            const float size = number.crit ? 40.0F : number.resisted ? 27.0F * 1.092F : 32.0F;
            const float cap = size * kCapEm * pose.scale * number.scale;
            const auto color = core::hud::styles::DamageNumberInk(number.base ? number.base : theme::Hud(theme::kFo76DefaultHud), number.crit, number.resisted);
            Caps(number.at.x, number.at.y + 2 - cap / 2, cap, std::to_string(number.value), Fade(color, alpha * pose.alpha), false, Align::Center,
                 0.0F, kDrop);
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
            const auto color = plate.color ? plate.color : hostile ? EnemyInk(palette)
                                                       : plate.disposition == Disposition::Friendly ? Tint(FriendlyInk(palette), palette) : palette.hud;
            const auto tint = Fade(color, alpha);
            // Bar: 315 x 16, #181c1d at 45% inside an opaque black edge, fill inset 4.
            constexpr float L = -157, R = 157, T = -15;
            Panel(X(L), Y(T), X(R), Y(0), Fade(kTrack, alpha), Fade(kBlack, alpha));
            const float inner0 = L + 4, inner1 = R - 4;
            const float health = std::clamp(plate.health, 0.0F, 1.0F);
            if (plate.trail > health)
                Box(X(inner0), Y(T + 4), X(inner0 + (inner1 - inner0) * std::min(plate.trail, 1.0F)), Y(T + 11), Fade(Mix(color, IM_COL32(60, 40, 60, 255), 0.6F), alpha));
            if (health > 0) Fill(X(inner0), Y(T + 4), X(inner0 + (inner1 - inner0) * health), Y(T + 11), color, alpha);
            if (plate.level >= 0) {
                // Level: #FFFFCB, tinted per disposition.
                const ImU32 box = hostile ? uicolors::Color(uicolors::Role::Enemy, IM_COL32(245, 117, 93, 255)) : plate.disposition == Disposition::Friendly ? Tint(IM_COL32(247, 204, 93, 255), palette)
                                                                                                                    : Tint(IM_COL32(255, 255, 203, 255), palette);
                Box(X(L + 10), Y(T - 33), X(L + 41), Y(T - 8), Fade(plate.color ? plate.color : box, alpha));
                // Roboto Condensed Bold: the nearest face we ship.
                Caps(X(L + 26), Y(T - 27), 15 * s, std::to_string(plate.level), Fade(kInk, alpha), true, Align::Center);
            }
            if (plate.legendary) Icon("hud.enemy.legendary", X(L + 25.5F), Y(T - 48.5F), 30 * s, color, alpha, kDrop);
            const auto name = Upper(plate.name);
            constexpr float kField0 = L + 53, kField1 = R - 55, kCap = 17;
            constexpr float kPawScale = kCap / 7.2F, kPaw = 7.0F * kPawScale + 10;
            const float paw = plate.pet ? kPaw : 0.0F;
            const float full = CapsWidth(kCap, name, true), field = kField1 - kField0 - paw;
            const float cap = full > field ? kCap * field / full : kCap;
            const float width = CapsWidth(cap, name, true);
            const float left = full > field ? kField0 : (kField0 + kField1 - width - paw) / 2;
            const float nameX = left + paw, capTop = T - 28 - (kCap - cap) * 0.67F;
            if (plate.pet)
                Marker(markers::Shape::Paw, X(left + 3.5F * kPawScale), Y(capTop) + cap * s / 2, kPawScale * s, {color, color, color, markers::kDark}, alpha);
            Caps(X(nameX), Y(capTop), cap * s, name, tint, true, Align::Left, 0.0F, kDrop);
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
        // Objective title: bold 16 (cap 11.4) with a hard copy, wrapping at 364.
        constexpr float kCap = 11.4F, kLine = 19, kWrap = 364;
        const auto inks = MarkerInks(palette);
        for (const auto& marker : markers) {
            const float a = alpha * marker.alpha, x = marker.at.x, y = marker.at.y;
            const auto tint = palette.hud;
            const bool quest = marker.kind == MarkerKind::QuestMain || marker.kind == MarkerKind::Quest || marker.kind == MarkerKind::SharedQuest;
            const bool pet = marker.type == MarkerType::Companion && marker.icon == "compass.pet";
            const auto shape = pet ? markers::Shape::Paw : fusionhud::core::fo76markers::World(marker.kind);
            const bool low = marker.kind == MarkerKind::Target || marker.kind == MarkerKind::Recon;
            const float scale = shape == markers::Shape::Star ? 0.6F : pet ? 2.4F : 1.0F;
            const float iconCy = shape == markers::Shape::Star ? y - 2 : low ? y - 9 : pet ? y - 18 : y - 14.5F;
            if (shape == markers::Shape::None) {
                const auto key = marker.kind == MarkerKind::Briefcase ? std::string_view{"compass.briefcase"}
                               : marker.kind == MarkerKind::Terminal  ? std::string_view{"compass.terminal"}
                               : marker.kind == MarkerKind::Alert     ? std::string_view{"hud.quest"}
                                                                      : std::string_view{marker.icon};
                Icon(key, x, y - 18, 34, marker.kind == MarkerKind::Alert ? EnemyInk(palette) : tint, a, kDrop);
                continue;
            }
            if (marker.pulseAge >= 0 && (shape == markers::Shape::QuestSquare || shape == markers::Shape::QuestDiamond)) {
                const auto pulse = core::hud::MarkerPulse(marker.pulseAge);
                markers::Silhouette(fo4::Canvas(), shape, fo4::Stage(x + GroupShift().x, iconCy + GroupShift().y),
                                    fo4::Px(22.0F * pulse.scale / markers::Bounds(shape).right), Fade(inks.gold, a * pulse.alpha * 0.69F));
            }
            auto look = inks;
            if (marker.kind == MarkerKind::Target) look.light = EnemyInk(palette);
            Marker(shape, x, iconCy, scale, look, a);
            const auto box = markers::Bounds(shape);
            const float iconRight = x + box.right * scale;
            const float labelCy = shape == markers::Shape::Star ? iconCy + markers::kStarCentre * scale : iconCy;
            if (marker.label.empty() || !(quest || marker.kind == MarkerKind::QuestNPC)) continue;
            const auto lines = Wrap(marker.label, kCap, kWrap, true, 7);
            float top = labelCy - kCap / 2 - kLine * static_cast<float>(lines.size() - 1) / 2;
            for (const auto& line : lines) {
                Caps(iconRight + 19, top, kCap, line, Fade(tint, a), true, Align::Left, 0.0F, kDrop);
                top += kLine;
            }
        }
    }

    void CrosshairGroup(const Crosshair& crosshair, const Palette& palette, float alpha) {
        Anchor(Edge::Center);
        const auto color = crosshair.hostile ? EnemyInk(palette) : palette.hud;
        const auto parts = styles::hudDraw::OwnParts(crosshair, styles::hudDraw::ReticleNow(crosshair));
        const auto centre = fo4::Stage(960, 540);
        const float unit = fo4::Px(1.0F);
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
        // Chevron (#F56245) at radius 158 pointing away from the centre, the explosive's icon at radius 134 (kept upright)
        // with a hard copy, pulsing every 28 frames.
        constexpr float cx = 960, cy = 540;
        const ImU32 kRed = uicolors::Color(uicolors::Role::Warning, colorblind::Recolor(colorblind::Role::Hostile, IM_COL32(245, 98, 69, 255)));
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
            Icon(key, icon.x, icon.y, 30 * core::hud::ExplosivePulse(warning.age), kRed, a, kDrop);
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
        Caps(cx + 2 * kStep + 16, cy - 8, 17, popup.label, Fade(palette.hud, a), false, Align::Left, 0.0F, kDrop);
    }
}
