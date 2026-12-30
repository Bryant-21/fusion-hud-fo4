#include "styles/WeaponPart.h"
#include "styles/ConditionPresentation.h"
#include "styles/ConditionFill.h"
#include "styles/pipboy3000/Hud.h"
#include "core/HudStyles.h"
#include "hud/HudRules.h"
#include "core/OverlayStyles.h"
#include "styles/pipboy3000/CompassMask.h"
#include "styles/HudCrosshair.h"
#include "styles/HudWidgets.h"
#include "hud/UiText.h"

#include <algorithm>
#include <format>
#include <numbers>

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
        float TextMidpoint(int first, float fallback) {
            const auto& vertices = kit::Canvas()->VtxBuffer;
            if (first >= vertices.Size) return fallback;
            const auto [lo, hi] = std::minmax_element(vertices.Data + first, vertices.Data + vertices.Size,
                [](const ImDrawVert& a, const ImDrawVert& b) { return a.pos.y < b.pos.y; });
            return (lo->pos.y + hi->pos.y) * 0.5F;
        }

        void NewVegasCondition(const screens::hud::ConditionSpan& span, float center, ImU32 ink) {
            const float width = span.x1 - span.x0;
            const float x = span.x0 + width * span.threshold;
            const float half = std::min(3.0F, std::min(x - span.x0, span.x1 - x) * 0.9F);
            const bool notch = span.condition <= 1 && span.threshold > 0 && span.threshold < 1 && half > 0.25F;
            const float top = center - 7.5F, bottom = center + 7.5F, depth = 4.5F;
            auto* list = kit::Canvas();
            const auto draw = [&](float fraction, ImU32 color) {
                if (fraction <= 0) return;
                const float end = span.x0 + width * fraction;
                if (!notch || end <= x - half) {
                    list->AddRectFilled(At(span.x0, top), At(end, bottom), color);
                    return;
                }
                // Trim the silhouette itself so HUD layout transforms also move the fill boundary.
                ImVec2 points[10];
                int n = 0;
                points[n++] = At(span.x0, top);
                points[n++] = At(x - half, top);
                if (end > x) points[n++] = At(x, top + depth);
                if (end > x + half) points[n++] = At(x + half, top);
                const float cut = depth * std::max(0.0F, 1.0F - std::abs(end - x) / half);
                points[n++] = At(end, top + cut);
                points[n++] = At(end, bottom - cut);
                if (end > x + half) points[n++] = At(x + half, bottom);
                if (end > x) points[n++] = At(x, bottom - depth);
                points[n++] = At(x - half, bottom);
                points[n++] = At(span.x0, bottom);
                list->AddConcavePolyFilled(points, n, color);
            };
            if (span.condition < 1) draw(1, Fade(ink, 0.25F));
            draw(std::clamp(span.condition, 0.0F, 1.0F), ink);
            if (span.condition > 1) {
                const float start = span.x1 - width * std::min(1.0F, span.condition - 1);
                list->AddRectFilled(At(start, center - 2.5F), At(span.x1, center + 2.5F), Fade(ink & IM_COL32_A_MASK, 0.75F));
            }
        }

        void Segments(float x, float y, float width, float fill, ImU32 ink, float height = 16, float pending = -1, float pendingAlpha = 0.45F) {
            const float end = width * std::clamp(fill, 0.0F, 1.0F), faint = width * std::clamp(pending, 0.0F, 1.0F);
            // The tick fills only the top of its art; the empty rest would leave the bar floating over its bracket.
            const float art = height / 0.691406F;
            // Whole ticks stretched to fill the width: a leftover part tick drew the art squashed into a sliver at the end.
            const int count = std::max(1, static_cast<int>(std::lround(width / 6.4F)));
            const float tick = width / static_cast<float>(count);
            for (int i = 0; i < count; ++i) {
                const float offset = tick * static_cast<float>(i);
                // The art's block ends at 18.8 of its 25 units; past that the atlas bleeds a column, which the next tick
                // covers but the last one left standing as a sliver by the end cap.
                const float block = offset + tick * 0.76F;
                const auto lit = [&](float from, float to, ImU32 color) {
                    if (offset >= to || block <= from) return;
                    kit::Canvas()->PushClipRect(At(x + std::max(offset, from), y), At(x + std::min(block, to), y + height), true);
                    Art("fnv.hud.tick", x + offset, y, tick, art, color);
                    kit::Canvas()->PopClipRect();
                };
                lit(0, width, Fade(ink, 0.18F));
                lit(0, end, ink);
                lit(end, faint, Fade(ink, pendingAlpha));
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
            const bars::Mirror mirror;
            Segments(x + 45, y + 3, 77, value, ink, 12);
        }
    }

    void HealthGroup(const Health& health, const Palette& colors, float alpha, const Fades& fades) {
        const auto palette = HealthPalette(colors, health);

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Health);
        const float radsAlpha = alpha * fades.rads, groupAlpha = alpha;
        alpha *= fades.hp;
        Shadowed([&] {
            Anchor(Edge::Left);
            const auto ink = Fade(palette.hud, alpha);
            // Right of the upright (53), short of the notch (290); the rule (51 units into the art) sits 3 under the
            // ticks, clear of the compass bracket below (659).
            constexpr float kLeft = 57, kWidth = 231, kRight = kLeft + kWidth;
            // Over the HP label, as the compass is under the bar; the group's alpha, as the bar fades out while full.
            if (health.vehicle >= 0) {
                const auto vehicle = Fade(colors.hud, groupAlpha);
                Vehicle(kLeft + 8, 590, 13, vehicle);
                Segments(kLeft + 24, 584, kWidth - 24, health.vehicle, vehicle, 12);
            }
            Text(kLeft, 604, 22, fusionhud::i18n::Text("$FusionHUD_HP", "HP"), ink);
            const float rads = std::clamp(health.rads, 0.0F, 1.0F);
            Segments(kLeft, 631, kWidth, std::clamp(health.hp, 0.0F, 1 - rads), Fade(HealthFillInk(colors, health), alpha * health.flashOpacity.value_or(1)), 16, health.Healed());
            Art("fnv.hud.bracket.hp", 42, 599, 400, 53.33F, ink);
            if (rads > 0) {
                kit::Canvas()->PushClipRect(At(kRight - rads * kWidth, 631), At(kRight, 647), true);
                Segments(kLeft, 631, kWidth, 1, Fade(RadsInk(palette), alpha * health.radsFlashOpacity.value_or(1)));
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
                const auto red = Fade(RadsInk(palette), radsAlpha);
                const float drop = BelowClock(true, 0);
                Ruler(979, 1238, 35 + drop, health.rads, true, red);
                if (health.radsGained > 0) {
                    Text(1232, 60 + drop, 15, fusionhud::i18n::Text("$RADS", "RADS"), red, Align::Right);
                    Text(1232 - TextWidth(15, fusionhud::i18n::Text("$RADS", "RADS")) - 4, 52 + drop, 27, std::format("+{}", health.radsGained), red, Align::Right);
                }
            }
        });
    }

    void RightGroup(const Right& right, const Palette& palette, float alpha, const Fades& fades) {
        const fusionui::styles::ConditionPresentation display(right, false, true);

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Weapon);
        Shadowed([&] {
            Anchor(Edge::Right);
            auto ink = Fade(ApInk(palette), alpha * fades.ap);
            {
                fusionui::fo4::hud::Part ap(fusionui::fo4::hud::LayoutId::Ap);
                // Level with HP on the left: the separator rule at 650, as HP's.
                Text(1232, 608, 19, fusionhud::i18n::Text("$FusionHUD_AP", "AP"), ink, Align::Right);
                // On the separator rule, right of its notch (~1000). A tick's art carries its gap on the right, so the run sits
                // 3.2 further from the bracket's ramp and 3.5 nearer its end cap to leave HP's gaps, mirrored.
                constexpr float kApLeft = 1004.2F, kApRight = 1235.5F, kApWidth = kApRight - kApLeft;
                {
                    const bars::Mirror mirror;
                    Segments(kApLeft, 631, kApWidth, ApAfterQueue(right), Fade(ink, right.flashOpacity.value_or(1)), 16, right.apCosts.empty() ? -1.0F : right.ap);
                    if (const float fatigue = std::clamp(right.fatigue, 0.0F, 1.0F); fatigue > 0) {
                        kit::Canvas()->PushClipRect(At(kApRight - fatigue * kApWidth, 631), At(kApRight, 647), true);
                        Segments(kApLeft, 631, kApWidth, 1, Fade(RadsInk(palette), alpha * fades.ap));
                        kit::Canvas()->PopClipRect();
                    }
                }
                Art("fnv.hud.bracket.ap", 951, 599, 400, 53.33F, ink);
            }
            // CND in the left bay (963-1108), ammo in the right one (1112-1237) under the rounded corner.
            const bool ammo = right.ammo.has_value();
            if (right.condition >= 0 || ammo)
                Art("fnv.hud.bracket.cnd", 951, 659, 400, 53.33F,
                    Fade(palette.hud, alpha * std::max(right.condition >= 0 ? fades.condition : 0.0F, ammo ? fades.ammo : 0.0F)));
            const bool nv = right.condition >= 0 && right.conditionNewVegas;
            constexpr float rowCenter = 679.0F;
            float centerY = At(0, rowCenter).y;
            if (ammo) {
                // Two guns with their own reserves make a line too long for the bay at full size.
                const auto line = screens::hud::AmmoLine(right, 1, "/", "|");
                const float size = line.size() > 10 ? 17.0F : 22.0F;
                const int first = kit::Canvas()->VtxBuffer.Size;
                Text(1232, 667 + (22 - size) / 2, size, line, Fade(palette.hud, alpha * fades.ammo), Align::Right);
                if (nv) centerY = TextMidpoint(first, centerY);
                if (!right.equippedArt.empty()) {
                    fusionhud::weaponlayout::Part picture(fusionhud::weaponlayout::Slot::Picture);
                    const float x1 = 1232 - TextWidth(size, line) - 6;
                    ConditionArt(right.equippedArt, 1, screens::hud::ArtEndingAt(right.equippedArt, 1116, 664, x1, 690), 664, x1, 690,
                                 Fade(palette.hud, alpha * fades.ammo));
                }
                // Under the counts, in the ammo bay: the picture fills the bay beside them.
                Text(1232, 691, 13, right.ammoName, Fade(palette.hud, alpha * fades.ammo), Align::Right, true, 116);
            }
            if (right.condition >= 0) {
                fusionhud::weaponlayout::Part layer(fusionhud::weaponlayout::Slot::Condition);
                ink = Fade(palette.hud, alpha * fades.condition);
                const float meterLeft = nv ? (right.leftCondition >= 0 ? 1001.0F : 1058.0F) : 1001.0F;
                const float center = rowCenter + (centerY - At(0, rowCenter).y) / Px(1);
                const float labelY = At(0, center).y;
                if (display.icon) Weapon(right, meterLeft - (display.swap && !display.percent.empty() ? 88 : display.text ? 61 : 17), center, 22, ink);
                if (!display.percent.empty()) Text(display.swap ? meterLeft - 4 : 1103, display.swap ? center - 9 : 691, 15, display.percent, ink, Align::Right, true, display.swap ? 74.0F : 100.0F);
                if (display.text) {
                    const auto label = fusionhud::i18n::Text("$ItemInfo_CND", "CND");
                    if (display.swap) Text(1103, 691, 15, label, ink, Align::Right, true, 70);
                    else if (nv) {
                        auto& vertices = kit::Canvas()->VtxBuffer;
                        const int first = vertices.Size;
                        Text(meterLeft - 4, center - 11, 20, label, ink, Align::Right, true, meterLeft - 960);
                        // Localized glyphs have different ascenders and descenders.
                        const float shift = std::round(labelY - TextMidpoint(first, labelY));
                        for (int i = first; i < vertices.Size; ++i) vertices[i].pos.y += shift;
                    } else Text(956, 670, 15, label, ink);
                }
                for (const auto& span : screens::hud::ConditionSpans(right, meterLeft, 1103, 6)) {
                    const bars::Mirror mirror(bars::WeaponReversed(false) && !span.art, At((span.x0 + span.x1) / 2, center).x);
                    if (nv) {
                        NewVegasCondition(span, center, ink);
                        continue;
                    }
                    const auto look = screens::hud::ConditionMeter(span.condition);
                    if (span.art) {
                        ConditionArt(*span.art, span.condition, span.x0, 664, span.x1, 688, ink);
                    } else if (span.threshold > 0 && !look.overRepaired) {
                        // A continuous bar: the ticks' own gaps would hide the notch.
                        Box(span.x0, 673, span.x1 - span.x0, 12, Fade(ink, 0.25F));
                        fusionui::styles::ConditionFill(kit::Canvas(), At(span.x0, 673), At(span.x1, 685), span.condition, span.threshold, ink, 0);
                    } else {
                        Segments(span.x0, 673, span.x1 - span.x0, look.fill, ink, 12);
                        if (look.overRepaired) Art("fnv.hud.repair_pips", span.x0, 663, span.x1 - span.x0, 9, ink);
                    }
                }
            }
            if (right.explosives >= 0) {
                fusionui::fo4::hud::Part grenades(fusionui::fo4::hud::LayoutId::Grenades);
                ink = Fade(palette.hud, alpha * fades.explosives);
                // In AP's bracket left of its label, clear of the FOD/H2O meters (555-577).
                ExplosiveIcon(right, 1013, 619, 20, ink);
                const auto count = std::to_string(right.explosives);
                Text(1027, 608, 19, count, ink);
                // After the count, up to AP's label.
                const float nameX = 1027 + TextWidth(19, count) + 8;
                Text(nameX, 612, 14, right.explosiveName, ink, Align::Left, true, 1224 - TextWidth(19, fusionhud::i18n::Text("$FusionHUD_AP", "AP")) - nameX);
            }
            // The readouts take the row over FOD/H2O (under them sit the grenades), so HEAT and FERAL go up one.
            const float lift = right.readouts.empty() ? 0.0F : 16.0F;
            ink = Fade(palette.hud, alpha * fades.overheat);
            if (right.overheat >= 0) {
                Text(956, 539 - lift, 15, fusionhud::i18n::Text("$FusionHUD_Heat", "HEAT"), ink);
                Segments(1001, 542 - lift, 231, right.overheat, ink, 10);
            }
            fusionui::fo4::hud::Part needsPart(fusionui::fo4::hud::LayoutId::Needs);
            Anchor(Edge::Right);
            ink = Fade(palette.hud, alpha * fades.needs);
            const auto strained = [&](float value) { return Fade(StrainInk(NeedStrain(value), palette), alpha * fades.needs); };
            Hardcore(fusionhud::i18n::Text("$FOOD", "FOOD"), right.hunger, 956, 570, strained(right.hunger));
            Hardcore("H2O", right.thirst, 1110, 570, strained(right.thirst));
            Hardcore(fusionhud::i18n::Text("$FusionHUD_SleepShort", "SLP"), SleepFill(right.sleep), 956, 585,
                     Fade(StrainInk(SleepStrain(right.sleep), palette), alpha * fades.needs));
            Hardcore(fusionhud::i18n::Text("$FusionHUD_HygieneShort", "HYG"), right.hygiene, 1110, 585, ink);
            {
                fusionui::fo4::hud::Part readoutsPart(fusionui::fo4::hud::LayoutId::Readouts);
                Readouts(right.readouts, 956, 564, 15, ink, false, true, 92);
            }
            if (right.feral >= 0) {
                Text(956, 556 - lift, 15, fusionhud::i18n::Text("$FusionHUD_Feral", "FERAL"), ink);  // between HEAT and FOD/H2O, which share 570
                const bars::Mirror mirror;
                Segments(1001, 559 - lift, 231, right.feral, ink, 12);
            }
            fusionui::fo4::hud::Part effectsPart(fusionui::fo4::hud::LayoutId::Effects);
            Anchor(Edge::Left);
            for (std::size_t i = 0; i < right.effects.size(); ++i) {
                const auto& effect = right.effects[i];
                const float x = 100 + static_cast<float>(i % 7) * 28;
                const float y = 615 - static_cast<float>(i / 7) * 34;
                const auto color = Fade(effect.negative ? WarningInk(palette) : palette.hud, alpha * fades.effects);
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
            if (!compass.dial) {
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
                        for (int repeat = -1; repeat <= 1; ++repeat) {
                            const float left = st::kClassicCompassCentreX + (static_cast<float>(repeat) - heading) * period;
                            if (left < x1 && left + period > x0) ArtBetween("fnv.compass.strip", left, strip, period, 50, Fade(ink, a), x0, x1);
                        }
                    }
                    s = e;
                }
            }
            const auto foot = [&](float position) { return fusionhud::helmetdial::Foot(*compass.dial, position, At, {640, 360}); };
            const auto markerX = [&](const CompassMarker& marker) {
                if (compass.dial) return foot(marker.position).x;
                return st::ClassicCompassMarkerX(marker.position, kCompassHalfView);
            };
            for (const auto& marker : compass.markers) {
                const float x = markerX(marker);
                const auto color = Fade(CompassInk(marker, palette), alpha);
                // The helmet's dial has more room than the strip, and its markers stand on the scale pointing down.
                const float grow = compass.dial ? 1.6F : 1.0F, footY = compass.dial ? foot(marker.position).y : 0.0F;
                const auto place = [&](float dx, float dy, float top) {
                    return compass.dial ? At(x - dx * grow, footY - dy * grow) : At(x + dx, top + dy);
                };
                const auto middle = [&](float strip, float size) { return compass.dial ? footY - size * grow / 2 : strip; };
                // The VHR art drew a few pixels wide (or a block) at this size.
                auto* list = kit::Canvas();
                namespace rules = fusionhud::hudrules;
                // Power armor and a provider's map-art point (a vehicle) always show their own icon; locations only
                // with [Status] bCompassLocationIcons.
                if (const auto mark = CompassMarkKey(marker); !mark.empty()) {
                    constexpr float enemyY = (st::kClassicCompassEnemyTop + st::kClassicCompassCapLine) / 2;
                    const bool downward = compass.dial && marker.icon.starts_with("compass.quest") && marker.icon != "compass.quest.door";
                    const float size = marker.pet ? 11.0F : 17.0F, y = middle(marker.pet ? enemyY : 688 + below, size);
                    icons::Draw(list, mark, At(x, y), Px(size * grow), color, 1, false, downward ? std::numbers::pi_v<float> : 0.0F);
                    HeightArrow(list, At, x + 9 * grow, y - 5, y + 5, marker.height, 2, color);
                } else if (marker.frame == "Provider" || rules::IsPowerArmorIconKey(marker.icon) ||
                           (rules::IsMapIconKey(marker.icon) && (!marker.isLocation || compass.locationIcons)))
                    MarkerIcon(marker.icon, x, middle(688 + below, 15), 15 * grow, Fade(color, marker.alpha * UndiscoveredAlpha(marker)));
                else if (marker.isLocation) {
                    const float y = 681 + below;
                    if (marker.undiscovered) list->AddTriangle(place(0, 1, y), place(4, 7.5F, y), place(-4, 7.5F, y), color, Px(1.25F * grow));
                    else list->AddTriangleFilled(place(0, 0, y), place(4.5F, 8, y), place(-4.5F, 8, y), color);
                }
                else if (marker.hostile || marker.icon == "compass.enemy") {
                    const float half = st::kClassicCompassEnemyWidth / 2 * grow;
                    const float bottom = compass.dial ? footY : st::kClassicCompassCapLine;
                    const float top = bottom - (st::kClassicCompassCapLine - st::kClassicCompassEnemyTop) * grow;
                    list->AddRectFilled(At(x - half, top), At(x + half, bottom), color);
                    HeightArrow(list, At, x + half + 3, top, bottom, marker.height, 2, color);
                } else if (marker.frame == "Corpse") {
                    constexpr auto style = fusionhud::hudrules::CompassStyle::kPipBoy3000;
                    const float h = fusionhud::hudrules::CompassSizes(style).icon * fusionhud::hudrules::CorpseMarkerScale(style), w = h * 0.3F;
                    const float y = 681 + below;
                    const ImVec2 pin[] = {place(0, 0, y), place(w, h / 3, y), place(w, h, y), place(-w, h, y), place(-w, h / 3, y)};
                    list->AddConvexPolyFilled(pin, 5, color);
                    HeightArrow(list, At, x + w * grow + 3, middle(y + h / 2, h) - h / 2, middle(y + h / 2, h) + h / 2, marker.height, 2, color);
                } else {
                    const float y = 680 + below;
                    const ImVec2 pin[] = {place(0, 0, y), place(4.5F, 5, y), place(4.5F, 15, y), place(-4.5F, 15, y), place(-4.5F, 5, y)};
                    list->AddConvexPolyFilled(pin, 5, color);
                    HeightArrow(list, At, x + 8 * grow, middle(y + 8, 15) - 5, middle(y + 8, 15) + 5, marker.height, 2, color);
                }
            }
            const auto x = [&](const CompassMarker& marker) { return markerX(marker); };
            const float size = compass.dial ? 13.0F : 10.0F;
            const auto width = [&](const CompassMarker& marker, const std::string& text) {
                return TextWidth(size, text) + CompassArrowWidth(marker, size) + static_cast<float>(marker.titleStars) * (size + 1);
            };
            constexpr float kRowStep = 8;  // any lower and the second row runs off the screen's bottom
            CompassTexts(compass.markers, x, width, [&](const CompassMarker& marker, const std::string& text, int row) {
                const auto color = Fade(CompassInk(marker, palette), alpha);
                const float y = compass.dial ? foot(marker.position).y - 41 - static_cast<float>(row) * 15 : 697 + below + static_cast<float>(row) * kRowStep, left = x(marker) - width(marker, text) / 2;
                Text(left, y, size, text, color);
                const float after = left + TextWidth(size, text);
                CompassArrow(kit::Canvas(), At, after, y + size * 0.6F, size, marker.arrow, compass.chevrons, color);
                for (int i = 0; i < marker.titleStars; ++i)
                    Icon("legendary.star", after + CompassArrowWidth(marker, size) + size * 0.6F + static_cast<float>(i) * (size + 1), y + size * 0.6F, size, color);
            });
            const ImVec2 caption = compass.dial ? foot(0) : ImVec2{45, 686 + below};
            Text(caption.x, caption.y + 19, size, fusionhud::i18n::Text("$FusionHUD_InsideObjectiveArea", "INSIDE OBJECTIVE AREA"), Fade(ink, AreaCaptionAlpha(insideArea, areaAge)),
                 compass.dial ? Align::Center : Align::Left);
        });
    }

    void QuestTracker(const std::vector<Quest>& quests, const Palette& palette, float alpha) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Quests);
        Shadowed([&] {
            Anchor(Edge::Left);
            const auto [ink, objectiveInk] = core::hud::styles::QuestTrackerInk(palette.hud, alpha);
            float y = BelowClock(false, 70);
            for (const auto& quest : quests) {
                if (quest.event) DownIcon("hud.quest", 52, y + 8, 18, ink);
                else QuestMark(quest, 52, y + 8, 18, ink, std::numbers::pi_v<float>);  // points down, like the world marker
                // 355 wide: clear of the encounter skull and bar (443..806) at the top centre.
                y = Wrapped(70, y, 19, 355, quest.title, ink, true, Align::Left);
                y = QuestTimer(70, y, 14, 355, quest.timer, objectiveInk, WarningInk(palette), Align::Left);
                for (const auto& objective : quest.objectives) y = ObjectiveRow(70, y, 15, 355, objective, objectiveInk, WarningInk(palette), Align::Left);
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
            const auto ink = Fade(StealthInk(stealth, palette), alpha);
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

    void EnemyGroup(const Enemy& enemy, const Palette& palette, float alpha, float lift) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Enemy);
        Shadowed([&] {
            Anchor(Edge::Center);
            const auto ink = Fade(enemy.color ? enemy.color : enemy.hostile ? EnemyInk(palette) : palette.hud, alpha);
            Art("fnv.hud.bracket.enemy", 500, 638 - lift, 400, 50, ink);
            // Between the bracket's end notches, on its rule.
            if (enemy.preview >= 0) Segments(546, 645 - lift, 192, enemy.preview, ink, 8, enemy.health, DamagePreviewBlink(ImGui::GetTime()));
            else Segments(546, 645 - lift, 192, enemy.health, ink, 8);
            Text(640, 657 - lift, 17, enemy.name, ink, Align::Center, true, 280);
            // A row under the name; the resistances under it step down for it.
            const float below = enemy.vehicle >= 0 ? 12.0F : 0.0F;
            if (enemy.vehicle >= 0) {
                Vehicle(555, 682 - lift, 11, ink);
                Segments(566, 678 - lift, 152, enemy.vehicle, ink, 8);
            }
            if (enemy.level >= 0) Text(496, 637 - lift, 15, std::to_string(enemy.level), ink, Align::Right);
            if (enemy.skull) Icon(enemy.skullIcon, 484, 665 - lift, 18, ink);
            const int stars = enemy.stars > 0 ? enemy.stars : enemy.legendary ? 1 : 0;
            for (int i = 0; i < stars; ++i) Icon("legendary.star", 788 + static_cast<float>(i) * 16, 645 - lift, 14, ink);
            if (enemy.boss) Icon("hud.team.leader", 788 + static_cast<float>(stars) * 16 + 2, 645 - lift, 16, ink);
            DotRow(enemy.dots, 781 + static_cast<float>(stars) * 16 + (enemy.boss ? 20 : 0), 645 - lift, 14, 18, ink);
            if (!enemy.healthText.empty()) {
                Text(640, 612 - lift, 14, enemy.healthText, ink, Align::Center);
                float x = 640 - static_cast<float>(enemy.resistances.size()) * 27;
                for (const auto& resistance : enemy.resistances) {
                    Icon(resistance.icon, x, 688 - lift + below, 14, ink);
                    Text(x + 10, 679 - lift + below, 12, std::to_string(resistance.value), ink);
                    x += 54;
                }
            }
            // Above the health numbers: the location name (700) sits under the resistances.
            if (!enemy.weapon.empty()) Text(640, 596 - lift, 12, enemy.weapon, ink, Align::Center, false, 280);
        });
    }

    void CritMeter(const Crit& crit, const Palette& palette, float alpha, float lift) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Crit);
        Shadowed([&] {
            Anchor(Edge::Center);
            const auto ink = Fade(palette.hud, alpha);
            Text(530, 552 - lift, 16, fusionhud::i18n::Text("$CRIT", "CRIT"), ink);
            Segments(585, 555 - lift, 167, crit.fill, Fade(ink, crit.flashOpacity.value_or(1)), 11);
            for (int i = 0; i < crit.maxBanks; ++i)
                Icon(i < crit.banks ? "legendary.star" : "legendary.star.empty", 619 + static_cast<float>(i) * 20, 583 - lift, 15, ink);
        });
    }

    void EncounterBar(const Encounter& encounter, const Palette& palette, float alpha, int row) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Encounter);
        Shadowed([&] {
            Anchor(Edge::Center);
            const auto ink = Fade(EnemyInk(palette), alpha);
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
                if (!xp.hint.empty()) PadText(1232, y - 66, 15, xp.hint, ink, Align::Right);  // over the ruler: the needs sit under it
            } else {
                Text(1232, y + 11, 13, "XP", ink, Align::Right);
                Text(1232 - TextWidth(13, "XP") - 2, y + 7, 32, std::format("+{}", xp.gained), ink, Align::Right);
            }
        });
    }

    void HoldPrompt(const Hold& hold, const Palette& palette, float alpha) {

        fusionhud::weaponlayout::PromptPart part(hold.progress >= 0);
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
            Text(956, 587, 15, label, ink);
            const float left = std::max(1001.0F, 956 + TextWidth(15, label) + 6);
            Segments(left, 590, 1232 - left, magicka.fill, Fade(MagickaInk(magicka, ink), magicka.flashOpacity.value_or(1)), 12);
        });
    }

    void Draw(const Frame& frame, const Palette& palette) {
        const float alpha = frame.alpha;
        const auto& fades = frame.fades;
        // Clear of the markers on the helmet's dial.
        const float lift = frame.compass.dial ? 75.0F : 0.0F;
        if (frame.magicka && !frame.powerArmor) pipboy3000::MagickaBar(*frame.magicka, palette, alpha * fades.magicka);
        if (!frame.powerArmor) pipboy3000::HealthGroup(frame.health, palette, alpha, fades);
        if (!frame.powerArmor) pipboy3000::RightGroup(frame.right, palette, alpha, fades);
        else if (const auto [right, armored] = PowerArmorEffects(frame.right, fades); !right.effects.empty()) pipboy3000::RightGroup(right, palette, alpha, armored);
        pipboy3000::CompassGroup(frame.compass, CompassPalette(frame.compass, palette), alpha * fades.compass, frame.insideArea, frame.powerArmor, frame.areaAge);
        pipboy3000::QuestTracker(frame.quests, palette, alpha * fades.quests);
        if (frame.enemy) pipboy3000::EnemyGroup(*frame.enemy, palette, alpha, lift);
        if (frame.stealth) pipboy3000::StealthBrackets(*frame.stealth, palette, alpha * fades.stealth);
        if (frame.crit) pipboy3000::CritMeter(*frame.crit, palette, alpha, lift);
        for (int row = 0; row < static_cast<int>(frame.encounters.size()); ++row)
            pipboy3000::EncounterBar(frame.encounters[row], palette, alpha, row);
        if (frame.xp) pipboy3000::ExperienceMeter(*frame.xp, palette, alpha * fades.xp);
        if (frame.hold) pipboy3000::HoldPrompt(*frame.hold, palette, alpha);
    }
}
