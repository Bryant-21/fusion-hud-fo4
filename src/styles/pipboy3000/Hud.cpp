#include "styles/pipboy3000/Hud.h"
#include "core/HudStyles.h"
#include "hud/HudRules.h"
#include "core/OverlayStyles.h"
#include "styles/pipboy3000/CompassMask.h"
#include "styles/HudCrosshair.h"
#include "styles/HudWidgets.h"
#include "hud/UiText.h"

#include <format>

namespace fusionui::styles::pipboy3000 {
    namespace {
        using namespace hudDraw;

        void Art(std::string_view key, float x, float y, float width, float height, ImU32 ink) {
            icons::DrawRect(kit::Canvas(), key, At(x, y), At(x + width, y + height), ink);
        }
        // A clip rect alone leaves the vertices, and the layout editor sizes a piece by its vertices (the compass
        // strip's copies made the compass box most of the screen wide). Pack art is axis-aligned four-vertex quads,
        // each cut with its UVs.
        void ArtBetween(std::string_view key, float x, float y, float width, float height, ImU32 ink, float x0, float x1) {
            auto* list = kit::Canvas();
            const int first = list->VtxBuffer.Size;
            Art(key, x, y, width, height, ink);
            const float left = At(x0, 0).x, right = At(x1, 0).x;
            for (int q = first; q + 4 <= list->VtxBuffer.Size; q += 4) {
                ImDrawVert* v = &list->VtxBuffer[q];
                const auto [lo, hi] = std::minmax_element(v, v + 4, [](const ImDrawVert& a, const ImDrawVert& b) { return a.pos.x < b.pos.x; });
                const float x0q = lo->pos.x, x1q = hi->pos.x, u0 = lo->uv.x, u1 = hi->uv.x;
                if (x1q <= x0q) continue;
                for (int i = 0; i < 4; ++i) {
                    const float cut = std::clamp(v[i].pos.x, left, right);
                    v[i].uv.x = u0 + (u1 - u0) * (cut - x0q) / (x1q - x0q);
                    v[i].pos.x = cut;
                }
            }
        }
        // FO3 / FNV quest markers point down; the shared quest art points up, so it is mirrored about its centre. The
        // art's own drop shadow is skipped, since it would land above; the classic halo (Shadowed) is offset after this
        // and falls below.
        void DownIcon(std::string_view key, float x, float y, float size, ImU32 ink) {
            auto* list = kit::Canvas();
            const int start = list->VtxBuffer.Size;
            icons::DrawGame(list, key, At(x, y), Px(size), ink | IM_COL32_A_MASK, static_cast<float>(ink >> IM_COL32_A_SHIFT) / 255, false);
            const float twice = 2 * At(x, y).y;
            for (int i = start; i < list->VtxBuffer.Size; ++i) list->VtxBuffer[i].pos.y = twice - list->VtxBuffer[i].pos.y;
        }
        void Segments(float x, float y, float width, float fill, ImU32 ink, float height = 16, float pending = -1) {
            const float end = width * std::clamp(fill, 0.0F, 1.0F), faint = width * std::clamp(pending, 0.0F, 1.0F);
            for (float offset = 0; offset < width; offset += 6.4F) {
                const float tick = std::min(6.4F, width - offset);
                Art("fnv.hud.tick", x + offset, y, tick, height, Fade(ink, 0.18F));
                const auto lit = [&](float from, float to, ImU32 color) {
                    if (offset >= to || offset + tick <= from) return;
                    kit::Canvas()->PushClipRect(At(x + std::max(offset, from), y), At(x + std::min(offset + tick, to), y + height), true);
                    Art("fnv.hud.tick", x + offset, y, tick, height, color);
                    kit::Canvas()->PopClipRect();
                };
                lit(0, end, ink);
                lit(end, faint, Fade(ink, 0.45F));
            }
        }
        void Ruler(float left, float right, float y, float fill, bool below, ImU32 ink) {
            constexpr float kFirst = 43, kLast = 3, kTick = 9;
            const float side = below ? 1.0F : -1.0F, x0 = left + kFirst, x1 = right - kLast;
            Line(left, y, right, y, ink, 2);
            Line(right, y - (below ? 0 : 29), right, y + (below ? 74 : 41), ink, 2);
            for (int i = 0; i <= 10; ++i) {
                const float x = x0 + (x1 - x0) * static_cast<float>(i) / 10;
                Line(x, y, x, y + side * kTick, ink, 1.5F);
            }
            const float x = x0 + (x1 - x0) * std::clamp(fill, 0.0F, 1.0F), tip = y + side * (kTick + 3), base = tip + side * 6;
            kit::Canvas()->AddTriangleFilled(At(x, tip), At(x + 4.5F, base), At(x - 4.5F, base), ink);
        }
        void Hardcore(std::string_view label, float value, float x, float y, ImU32 ink) {
            if (value < 0) return;
            Text(x, y, 15, label, ink);
            Segments(x + 45, y + 3, 77, value, ink, 12);
        }
    }

    void HealthGroup(const Health& health, const Palette& palette, float alpha, const Fades& fades) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Health);
        const float radsAlpha = alpha * fades.rads;
        alpha *= fades.hp;
        Shadowed([&] {
            Anchor(Edge::Left);
            const auto ink = Fade(palette.hud, alpha);
            // Right of the upright (53), short of the notch (290); the rule (51 units into the art) sits 3 under the
            // ticks, clear of the compass bracket below (659).
            constexpr float kLeft = 57, kWidth = 231, kRight = kLeft + kWidth;
            Text(kLeft, 604, 22, "HP", ink);
            const float rads = std::clamp(health.rads, 0.0F, 1.0F);
            Segments(kLeft, 631, kWidth, std::clamp(health.hp, 0.0F, 1 - rads), ink);
            Art("fnv.hud.bracket.hp", 42, 599, 400, 53.33F, ink);
            if (rads > 0) {
                kit::Canvas()->PushClipRect(At(kRight - rads * kWidth, 631), At(kRight, 647), true);
                Segments(kLeft, 631, kWidth, 1, Fade(palette.hostile, alpha));
                kit::Canvas()->PopClipRect();
            }
            Text(kRight + 30, 625, 17, health.value, ink);
            DotRow(health.dots, kRight + 40 + TextWidth(17, health.value), 634, 16, 20, ink);
            if (health.glow > 0) {
                const auto glow = Fade(IM_COL32(142, 229, 57, 255), alpha);
                const float end = kLeft + kWidth * std::clamp(health.glow, 0.0F, health.hp);
                kit::Canvas()->PushClipRect(At(kLeft, 631), At(end, 647), true);
                for (float x = 37; x < end; x += 8) Line(x, 647, x + 12, 631, glow, 2);
                kit::Canvas()->PopClipRect();
            }
            fusionui::fo4::hud::Part radiation(fusionui::fo4::hud::LayoutId::Radiation);
            Anchor(Edge::Right);
            if (health.radiation || health.radsGained > 0) {
                const auto red = Fade(palette.hostile, radsAlpha);
                Ruler(979, 1238, 35, health.rads, true, red);
                if (health.radsGained > 0) {
                    Text(1232, 60, 15, fusionhud::i18n::Text("$RADS", "RADS"), red, Align::Right);
                    Text(1232 - TextWidth(15, fusionhud::i18n::Text("$RADS", "RADS")) - 4, 52, 27, std::format("+{}", health.radsGained), red, Align::Right);
                }
            }
        });
    }

    void RightGroup(const Right& right, const Palette& palette, float alpha, const Fades& fades) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Weapon);
        Shadowed([&] {
            Anchor(Edge::Right);
            auto ink = Fade(palette.hud, alpha * fades.ap);
            {
                fusionui::fo4::hud::Part ap(fusionui::fo4::hud::LayoutId::Ap);
                Text(1232, 628, 19, "AP", ink, Align::Right);
                Segments(1001, 651, 231, ApAfterQueue(right), ink, 16, right.apCosts.empty() ? -1.0F : right.ap);  // on the separator rule (670), right of its notch (~1000)
                Art("fnv.hud.bracket.ap", 951, 619, 400, 53.33F, ink);
            }
            // The CND separator hangs from the AP rule (y 670): CND in its left bay (963-1108), ammo in the
            // right one (1112-1237) under the rounded corner; it shows while either does.
            const bool ammo = right.ammo.has_value();
            if (right.condition >= 0 || ammo)
                Art("fnv.hud.bracket.cnd", 951, 668, 400, 53.33F,
                    Fade(palette.hud, alpha * std::max(right.condition >= 0 ? fades.condition : 0.0F, ammo ? fades.ammo : 0.0F)));
            if (ammo) {
                // Two guns with their own reserves make a line too long for the bay at full size.
                const auto line = screens::hud::AmmoLine(right, 1, "/", "|");
                const float size = line.size() > 10 ? 17.0F : 22.0F;
                Text(1232, 676 + (22 - size) / 2, size, line, Fade(palette.hud, alpha * fades.ammo), Align::Right);
            }
            ink = Fade(palette.hud, alpha * fades.condition);
            if (right.condition >= 0) Text(956, 679, 15, fusionhud::i18n::Text("$ItemInfo_CND", "CND"), ink);
            for (const auto& span : screens::hud::ConditionSpans(right, 1001, 1103, 6)) {
                const auto look = screens::hud::ConditionMeter(span.condition);
                if (span.art) {
                    ConditionArt(*span.art, span.condition, span.x0, 673, span.x1, 697, ink);
                } else {
                    Segments(span.x0, 682, span.x1 - span.x0, look.fill, ink, 12);
                    if (look.overRepaired) Art("fnv.hud.repair_pips", span.x0, 672, span.x1 - span.x0, 9, ink);
                }
            }
            ink = Fade(palette.hud, alpha * fades.explosives);
            if (right.explosives >= 0) {
                // Clear of the FOD/H2O meters (575-597).
                ExplosiveIcon(right, 1013, 639, 20, ink);
                Text(1027, 628, 19, std::to_string(right.explosives), ink);
            }
            ink = Fade(palette.hud, alpha * fades.overheat);
            if (right.overheat >= 0) {
                Text(956, 559, 15, fusionhud::i18n::Text("$FusionHUD_Heat", "HEAT"), ink);
                Segments(1001, 562, 231, right.overheat, ink, 10);
            }
            fusionui::fo4::hud::Part needsPart(fusionui::fo4::hud::LayoutId::Needs);
            Anchor(Edge::Right);
            ink = Fade(palette.hud, alpha * fades.needs);
            Hardcore(fusionhud::i18n::Text("$FOOD", "FOOD"), right.hunger, 956, 590, ink);
            Hardcore("H2O", right.thirst, 1110, 590, ink);
            if (right.feral >= 0) {
                Text(956, 576, 15, fusionhud::i18n::Text("$FusionHUD_Feral", "FERAL"), ink);  // between HEAT and FOD/H2O, which share 590
                Segments(1001, 579, 231, right.feral, ink, 12);
            }
            fusionui::fo4::hud::Part effectsPart(fusionui::fo4::hud::LayoutId::Effects);
            Anchor(Edge::Left);
            for (std::size_t i = 0; i < right.effects.size(); ++i) {
                const auto& effect = right.effects[i];
                const float x = 100 + static_cast<float>(i % 7) * 28;
                const float y = 615 - static_cast<float>(i / 7) * 34;
                const auto color = Fade(effect.negative ? palette.hostile : palette.hud, alpha * fades.effects);
                Icon(effect.icon, x, y, 23, color);
                if (effect.count > 1) Text(x + 9, y, 12, std::to_string(effect.count), color);
                if (effect.remaining >= 0) Meter(x - 11, y + 14, 22, 2, effect.remaining, color);
            }
        });
    }

    void CompassGroup(const Compass& compass, const Palette& palette, float alpha, bool insideArea, bool, float areaAge) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Compass);
        Shadowed([&] {
            Anchor(Edge::Left);
            const auto ink = Fade(palette.hud, alpha);
            namespace st = core::hud::styles;
            constexpr float strip = st::kClassicCompassStripY, below = strip - 648;
            Art("fnv.hud.bracket.compass", st::kClassicCompassBracketX, st::kClassicCompassBracketY, st::kClassicCompassBracketWidth, 53.33F, ink);
            // The mask's 64 flat columns stepped visibly at the fades.
            constexpr int kSlices = 8, kCount = static_cast<int>(CompassOpacity.size()) * kSlices;
            constexpr float period = st::kClassicCompassStripPeriod, slice = st::kClassicCompassStripWidth / kCount;
            const auto opacity = [](int s) {
                const float p = std::clamp((static_cast<float>(s) + 0.5F) / kSlices - 0.5F, 0.0F, CompassOpacity.size() - 1.0F);
                const auto i = static_cast<std::size_t>(p);
                const float next = CompassOpacity[std::min(i + 1, CompassOpacity.size() - 1)];
                return (CompassOpacity[i] + (next - CompassOpacity[i]) * (p - static_cast<float>(i))) / 255.0F;
            };
            const float heading = std::fmod(compass.heading + 360, 360.0F) / 360;
            for (int s = 0; s < kCount;) {
                const float a = opacity(s);
                int e = s + 1;
                while (e < kCount && opacity(e) == a) ++e;
                if (a > 0) {
                    const float x0 = st::kClassicCompassStripX + static_cast<float>(s) * slice, x1 = st::kClassicCompassStripX + static_cast<float>(e) * slice;
                    kit::Canvas()->PushClipRect(At(x0, strip), At(x1, strip + 39), true);
                    for (int repeat = -1; repeat <= 1; ++repeat) {
                        const float left = st::kClassicCompassCentreX + (static_cast<float>(repeat) - heading) * period;
                        if (left < x1 && left + period > x0) ArtBetween("fnv.compass.strip", left, strip, period, 50, Fade(ink, a), x0, x1);
                    }
                    kit::Canvas()->PopClipRect();
                }
                s = e;
            }
            const auto markerX = [](const CompassMarker& marker) {
                const bool pinned = std::abs(marker.position) >= 1 && !marker.isLocation && !marker.hostile && marker.icon != "compass.enemy";
                return st::ClassicCompassMarkerX(marker.position, pinned, kCompassHalfView);
            };
            for (const auto& marker : compass.markers) {
                const float x = markerX(marker);
                const auto color = Fade(CompassInk(marker, palette), alpha);
                // The VHR art drew a few pixels wide (or a block) at this size.
                auto* list = kit::Canvas();
                namespace rules = fusionhud::hudrules;
                // Power armor and a provider's map-art point (a vehicle) always show their own icon; locations only
                // with [Status] bLocationIcons.
                if (rules::IsPowerArmorIconKey(marker.icon) || (rules::IsMapIconKey(marker.icon) && (!marker.isLocation || compass.locationIcons)))
                    MarkerIcon(marker.icon, x, 692.5F + below, 15, Fade(color, marker.alpha * UndiscoveredAlpha(marker)));
                else if (marker.isLocation) list->AddTriangleFilled(At(x, 681 + below), At(x + 4.5F, 689 + below), At(x - 4.5F, 689 + below), color);
                else if (marker.hostile || marker.icon == "compass.enemy") {
                    constexpr float half = st::kClassicCompassEnemyWidth / 2, top = st::kClassicCompassEnemyTop, bottom = st::kClassicCompassCapLine;
                    list->AddRectFilled(At(x - half, top), At(x + half, bottom), color);
                    HeightArrow(list, At, x + half + 3, top, bottom, marker.height, 2, color);
                } else if (marker.frame == "Corpse") {
                    constexpr auto style = fusionhud::hudrules::CompassStyle::kPipBoy3000;
                    const float h = fusionhud::hudrules::CompassSizes(style).icon * fusionhud::hudrules::CorpseMarkerScale(style), w = h * 0.3F;
                    const float y = 681 + below;
                    const ImVec2 pin[] = {At(x, y), At(x + w, y + h / 3), At(x + w, y + h), At(x - w, y + h), At(x - w, y + h / 3)};
                    list->AddConvexPolyFilled(pin, 5, color);
                    HeightArrow(list, At, x + w + 3, y, y + h, marker.height, 2, color);
                } else {
                    const float y = 680 + below;
                    const ImVec2 pin[] = {At(x, y), At(x + 4.5F, y + 5), At(x + 4.5F, y + 15), At(x - 4.5F, y + 15), At(x - 4.5F, y + 5)};
                    list->AddConvexPolyFilled(pin, 5, color);
                    HeightArrow(list, At, x + 8, y + 3, y + 13, marker.height, 2, color);
                }
            }
            const auto x = [&](const CompassMarker& marker) { return markerX(marker); };
            const auto width = [](const CompassMarker& marker, const std::string& text) {
                return TextWidth(10, text) + CompassArrowWidth(marker, 10) + marker.titleStars * 11.0F;
            };
            CompassTexts(compass.markers, x, width, [&](const CompassMarker& marker, const std::string& text, int row) {
                const auto color = Fade(CompassInk(marker, palette), alpha);
                const float y = 697 + below + static_cast<float>(row) * 11, left = x(marker) - width(marker, text) / 2;
                Text(left, y, 10, text, color);
                const float after = left + TextWidth(10, text);
                CompassArrow(kit::Canvas(), At, after, y + 6, 10, marker.arrow, compass.chevrons, color);
                for (int i = 0; i < marker.titleStars; ++i)
                    Icon("legendary.star", after + CompassArrowWidth(marker, 10) + 6 + static_cast<float>(i) * 11, y + 6, 10, color);
            });
            Text(45, 705 + below, 10, fusionhud::i18n::Text("$FusionHUD_InsideObjectiveArea", "INSIDE OBJECTIVE AREA"), Fade(ink, AreaCaptionAlpha(insideArea, areaAge)));
        });
    }

    void QuestTracker(const std::vector<Quest>& quests, const Palette& palette, float alpha) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Quests);
        Shadowed([&] {
            Anchor(Edge::Left);
            const auto [ink, objectiveInk] = core::hud::styles::QuestTrackerInk(palette.hud, alpha);
            float y = 70;
            for (const auto& quest : quests) {
                DownIcon(QuestIconKey(quest), 52, y + 8, 18 * QuestIconScale(quest), QuestIconInk(quest, ink));
                // 355 wide: clear of the encounter skull and bar (443..806) at the top centre.
                y = Wrapped(70, y, 19, 355, quest.title, ink, true, Align::Left);
                y = QuestTimer(70, y, 14, 355, quest.timer, objectiveInk, palette.hostile, Align::Left);
                for (const auto& objective : quest.objectives) y = ObjectiveRow(70, y, 15, 355, objective, objectiveInk, palette.hostile, Align::Left);
                if (quest.event) Line(70, y + 2, 426, y + 2, Fade(ink, 0.5F));
                y += 17;
            }
            if (alpha > 0 && !quests.empty()) ReserveNotice(y);
        });
    }

    void StealthBrackets(const Stealth& stealth, const Palette& palette, float alpha) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Stealth);
        Shadowed([&] {
            Anchor(Edge::Center);
            const bool warning = stealth.level == StealthLevel::Caution || stealth.level == StealthLevel::Danger;
            const auto ink = Fade(warning ? palette.hostile : palette.hud, alpha);
            // Classic HUD Remastered's meter: the text centred between tall brackets that sit FO4's own eased bracket gap
            // (up to 70 units) beyond it, so they close in and spread as FO4's do.
            constexpr float kSize = 17, kTop = 155, kBottom = 188, kFoot = 5;
            Text(640, 163, kSize, stealth.text, ink, Align::Center);
            const float half = TextWidth(kSize, stealth.text) / 2 + 8 + std::clamp(stealth.spread, 0.0F, 1.0F) * 70;
            for (const float side : {-1.0F, 1.0F}) {
                const float x = 640 + side * half;
                Line(x, kTop, x, kBottom, ink, 2);
                Line(x, kTop, x - side * kFoot, kTop, ink, 2);
                Line(x, kBottom, x - side * kFoot, kBottom, ink, 2);
            }
        });
    }

    void EnemyGroup(const Enemy& enemy, const Palette& palette, float alpha) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Enemy);
        Shadowed([&] {
            Anchor(Edge::Center);
            const auto ink = Fade(enemy.color ? enemy.color : enemy.hostile ? palette.hostile : palette.hud, alpha);
            Art("fnv.hud.bracket.enemy", 500, 638, 400, 50, ink);
            Segments(530, 642, 222, enemy.health, ink, 9);  // inside the bracket rule (529..754)
            Text(640, 657, 17, enemy.name, ink, Align::Center, true, 280);
            if (enemy.level >= 0) Text(496, 637, 15, std::to_string(enemy.level), ink, Align::Right);
            if (enemy.skull) Icon(enemy.skullIcon, 484, 665, 18, ink);
            const int stars = enemy.stars > 0 ? enemy.stars : enemy.legendary ? 1 : 0;
            for (int i = 0; i < stars; ++i) Icon("legendary.star", 788 + static_cast<float>(i) * 16, 645, 14, ink);
            if (enemy.boss) Icon("hud.team.leader", 788 + static_cast<float>(stars) * 16 + 2, 645, 16, ink);
            DotRow(enemy.dots, 781 + static_cast<float>(stars) * 16 + (enemy.boss ? 20 : 0), 645, 14, 18, ink);
            if (!enemy.healthText.empty()) {
                Text(640, 612, 14, enemy.healthText, ink, Align::Center);
                float x = 640 - static_cast<float>(enemy.resistances.size()) * 27;
                for (const auto& resistance : enemy.resistances) {
                    Icon(resistance.icon, x, 688, 14, ink);
                    Text(x + 10, 679, 12, std::to_string(resistance.value), ink);
                    x += 54;
                }
            }
            if (!enemy.stealth.empty()) pipboy3000::StealthBrackets({enemy.stealth, enemy.stealthLevel, enemy.stealthSpread}, palette, alpha);
        });
    }

    void CritMeter(const Crit& crit, const Palette& palette, float alpha) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Crit);
        Shadowed([&] {
            Anchor(Edge::Center);
            const auto ink = Fade(palette.hud, alpha);
            Text(530, 552, 16, fusionhud::i18n::Text("$CRIT", "CRIT"), ink);
            Segments(585, 555, 167, crit.fill, ink, 11);
            for (int i = 0; i < crit.maxBanks; ++i)
                Icon(i < crit.banks ? "legendary.star" : "legendary.star.empty", 619 + static_cast<float>(i) * 20, 583, 15, ink);
        });
    }

    void EncounterBar(const Encounter& encounter, const Palette& palette, float alpha, int row) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Encounter);
        Shadowed([&] {
            Anchor(Edge::Center);
            const auto ink = Fade(palette.hostile, alpha);
            const float dy = 45.0F * static_cast<float>(row);
            Text(640, 101 + dy, 19, encounter.name, ink, Align::Center, true, 330);
            Icon(encounter.icon, 454, 134 + dy, 22, ink);
            Segments(474, 128 + dy, 332, encounter.health, ink, 10);
        });
    }

    void ExperienceMeter(const Experience& xp, const Palette& palette, float alpha) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Experience);
        Shadowed([&] {
            Anchor(Edge::Right);
            const auto ink = Fade(palette.hud, alpha);
            constexpr float y = core::hud::styles::kClassicXpRulerY;
            Ruler(979, 1238, y, fusionui::screens::hud::RollExperience(xp.from, xp.to, xp.age).fill, false, ink);
            const int level = xp.level;
            Text(1003, y - 42, 19, std::to_string(level), ink, Align::Center);
            Text(1211, y - 42, 19, std::to_string(level + 1), ink, Align::Center);
            if (xp.levelUp) {
                Text(1232, y + 10, 24, fusionhud::i18n::Text("$LEVEL UP", "LEVEL UP"), ink, Align::Right);
                if (!xp.hint.empty()) Text(1232, y - 66, 15, xp.hint, ink, Align::Right);  // over the ruler: the needs sit under it
            } else {
                Text(1232, y + 11, 13, "XP", ink, Align::Right);
                Text(1232 - TextWidth(13, "XP") - 2, y + 7, 32, std::format("+{}", xp.gained), ink, Align::Right);
            }
        });
    }

    void HoldPrompt(const Hold& hold, const Palette& palette, float alpha) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Hold);
        Shadowed([&] {
            Anchor(Edge::Center);
            const auto ink = Fade(palette.hud, alpha);
            Text(640, 409, 17, hold.title, ink, Align::Center, true, 390);
            RolloverHintRow(hold, 640, 436, 19, ink, 390);
            if (hold.progress >= 0) Segments(536, 466, 208, hold.progress, ink, 10);
        });
    }

    void CrosshairGroup(const Crosshair& crosshair, const Palette& palette, float alpha) {
        const auto prefix = "fnv.crosshair.";
        const std::string standard = std::string(prefix) + "standard", filled = std::string(prefix) + "filled";
        ReticleArt(crosshair, palette, alpha, 42, standard, filled, filled, filled,
                   [&](const core::hud::ReticleLayer& layer, ImU32 ink, const core::hud::ReticleFrame& now) {
            const auto centre = At(640, 360);
            const float fade = static_cast<float>(ink >> IM_COL32_A_SHIFT) / 255;
            const auto shadow = [&](auto&& paint) { StyleShadow(fade, paint); };
            // FNV has no dot art; holstered it shows a small dot, as the fo4 and fo76 styles do.
            if (layer.state == static_cast<int>(Reticle::Dot)) {
                const auto dot = [&](ImVec2 offset, ImU32 tint) {
                    kit::Canvas()->AddCircleFilled({centre.x + offset.x, centre.y + offset.y}, Px(2.0F * layer.grow), tint);
                };
                shadow(dot);
                dot({0, 0}, ink);
                return true;
            }
            if (layer.state != static_cast<int>(Reticle::Standard)) return false;
            // FNV's > < halves slide apart with spread at their own size, as its HUD does, rather than the art growing.
            Picture(kit::Canvas(), centre, Px(42 * layer.grow), Px(core::hud::ReticleOpen(now.radius) / 1.5F), ink, standard, shadow, false);
            return true;
        });
    }

    void MagickaBar(const Magicka& magicka, const Palette& palette, float alpha) {
        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Magicka);
        core::hud::styles::MarkMagicka();
        Shadowed([&] {
            Anchor(Edge::Right);
            const float a = alpha * magicka.alpha;
            const auto ink = Fade(palette.hud, a);
            const auto label = magicka.label.empty() ? std::string("MP") : magicka.label;
            Text(956, 607, 15, label, ink);
            const float left = std::max(1001.0F, 956 + TextWidth(15, label) + 6);
            Segments(left, 610, 1232 - left, magicka.fill, Fade(MagickaInk(magicka, ink), magicka.flashOpacity.value_or(1)), 12);
        });
    }

    void Draw(const Frame& frame, const Palette& palette) {
        const float alpha = frame.alpha;
        const auto& fades = frame.fades;
        if (frame.magicka && !frame.powerArmor) pipboy3000::MagickaBar(*frame.magicka, palette, alpha * fades.magicka);
        if (!frame.powerArmor) pipboy3000::HealthGroup(frame.health, palette, alpha, fades);
        if (!frame.powerArmor) pipboy3000::RightGroup(frame.right, palette, alpha, fades);
        else if (const auto [right, armored] = PowerArmorEffects(frame.right, fades); !right.effects.empty()) pipboy3000::RightGroup(right, palette, alpha, armored);
        pipboy3000::CompassGroup(frame.compass, palette, alpha * fades.compass, frame.insideArea, frame.powerArmor, frame.areaAge);
        pipboy3000::QuestTracker(frame.quests, palette, alpha * fades.quests);
        if (frame.enemy) pipboy3000::EnemyGroup(*frame.enemy, palette, alpha);
        else if (frame.stealth) pipboy3000::StealthBrackets(*frame.stealth, palette, alpha);
        if (frame.crit) pipboy3000::CritMeter(*frame.crit, palette, alpha);
        for (int row = 0; row < static_cast<int>(frame.encounters.size()); ++row)
            pipboy3000::EncounterBar(frame.encounters[row], palette, alpha, row);
        if (frame.xp) pipboy3000::ExperienceMeter(*frame.xp, palette, alpha * fades.xp);
        if (frame.hold) pipboy3000::HoldPrompt(*frame.hold, palette, alpha);
    }
}
