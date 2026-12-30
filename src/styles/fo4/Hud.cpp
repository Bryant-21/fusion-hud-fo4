#include "styles/WeaponPart.h"
#include "styles/BarDirection.h"
#include "styles/ConditionPresentation.h"
#include "styles/RightCondition.h"
#include "styles/fo4/Hud.h"
#include "core/HudStyles.h"
#include "hud/HudRules.h"
#include "styles/HudCrosshair.h"
#include "styles/HudWidgets.h"

#include "fusionui/Icons.h"
#include "fusionui/Crosshairs.h"
#include "fusionui/GameStyle.h"
#include "fusionui/fo4/Hud.h"
#include "fusionui/modern/Theme.h"
#include "core/Crosshairs.h"
#include "core/Fo4HudGeometry.h"
#include "core/HudAnim.h"
#include "core/InventoryRows.h"
#include "hud/UiText.h"

#include <array>
#include <cmath>
#include <format>
#include <span>
#include <utility>

namespace fusionui::styles::fo4 {
    using namespace hudDraw;
    namespace geo = core::hud::fo4;
    using Layout = fusionui::fo4::hud::LayoutId;

    namespace {
        float Clamp01(float value) { return std::isfinite(value) ? std::clamp(value, 0.0F, 1.0F) : 0.0F; }

        // Flash's 2-unit gutter less the movie font's taller ascent, fitted against a render of HUDMenu.swf.
        float FieldTop(float y0, float size) { return y0 + 2 - (0.5F + 0.045F * size); }

        void Field(float x0, float y0, float x1, float size, std::string_view text, ImU32 ink, Align align, bool bold = true,
                   float tracking = 0, float fit = 0) {
            const float x = align == Align::Left ? x0 : align == Align::Right ? x1 - 0.7F : (x0 + x1) / 2;
            // London's type is wider than Roboto Condensed: keep it inside the stock field so HP and RADS clear their art.
            if (fit == 0 && fusionui::gamestyle::LondonType()) fit = x1 - x0;
            Text(x, FieldTop(y0, size), size, text, ink, align, bold, fit, tracking);
        }

        void Fill(geo::Span span, float y, ImU32 ink) {
            if (span.x1 > span.x0) Box(span.x0, y, span.x1 - span.x0, geo::kMeterHeight, ink);
        }

        // Bracket_mc (shape 564).
        void Bracket(float x, float y, ImU32 ink) {
            Box(x - 2, y, 2, 8, ink);
            Box(x + geo::kMeterWidth, y, 2, 8, ink);
            Box(x - 2, y + 6, geo::kMeterWidth + 4, 2, ink);
        }

        // Shapes 490 / 492.
        void SquareBracket(float x, float y, bool left, ImU32 ink) {
            Box(left ? x : x + geo::kStealthBracketWidth - 2, y, 2, geo::kStealthBracketHeight, ink);
            Box(x, y, geo::kStealthBracketWidth, 2, ink);
            Box(x, y + geo::kStealthBracketHeight - 2, geo::kStealthBracketWidth, 2, ink);
        }

        void Polygon(std::span<const ImVec2> points, float x, float y, bool flip, ImU32 ink) {
            std::array<ImVec2, 16> at{};
            for (std::size_t i = 0; i < points.size() && i < at.size(); ++i)
                at[i] = At(x + (flip ? -points[i].x : points[i].x), y + (flip ? -points[i].y : points[i].y));
            kit::Canvas()->AddConcavePolyFilled(at.data(), static_cast<int>(std::min(points.size(), at.size())), ink);
        }

        // Shape 24, the AbovePlayer / BelowPlayer chevron.
        void Chevron(float x, float y, bool up, ImU32 ink) {
            static constexpr std::array<ImVec2, 12> points{{{-4.9F, -3.08F}, {0, 1.27F}, {4.9F, -3.08F}, {5.45F, -3.28F}, {5.95F, -3.03F},
                                                            {6.15F, -2.48F}, {5.9F, -1.98F}, {0, 3.27F}, {-5.9F, -1.98F}, {-6.15F, -2.48F},
                                                            {-5.95F, -3.03F}, {-5.45F, -3.28F}}};
            Polygon(points, x, y, up, ink);
        }

        // Shape 395, the Recon / EnemyTargeted diamond.
        void Diamond(float x, float y, ImU32 ink) {
            static constexpr std::array<ImVec2, 4> points{{{5.25F, -0.05F}, {0, 8.4F}, {-5.2F, 0}, {0.05F, -8.45F}}};
            Polygon(points, x, y, false, ink);
        }

        // Shapes 428 / 425.
        void Pin(float x, float line, bool outline, ImU32 ink) {
            if (outline) {
                Box(x - 6.4F, line - 35, 12.8F, 1.1F, ink);
                Box(x - 6.4F, line - 23.05F, 12.8F, 1, ink);
                Box(x - 6.4F, line - 33.9F, 1, 10.85F, ink);
                Box(x + 5.4F, line - 33.9F, 1, 10.85F, ink);
            } else {
                Box(x - 6.4F, line - 35, 12.7F, 13, ink);
            }
            Box(x - 1.1F, line - 22.05F, 2.2F, 22.05F, ink);
        }

        // Shape 392 (QuestDoorMarker at 0.705).
        void DoorPin(float x, float line, ImU32 ink) {
            const auto px = [x](float local) { return x - 8.7F + 0.705F * local; };
            const auto py = [line](float local) { return line - 35 + 0.706F * local; };
            const auto rect = [&](float x0, float y0, float x1, float y1) { Box(px(x0), py(y0), px(x1) - px(x0), py(y1) - py(y0), ink); };
            rect(6.65F, -5.2F, 18.05F, 6.2F);
            rect(11.35F, 6.2F, 13.35F, 17.25F);
            rect(-0.55F, 15.8F, 25.05F, 18.3F);
            rect(-0.55F, 46.9F, 25.05F, 49.35F);
            rect(-0.55F, 18.3F, 1.9F, 46.9F);
            rect(22.55F, 18.3F, 25.05F, 46.9F);
            rect(4.5F, 21.3F, 19.95F, 23.8F);
            rect(4.5F, 26.35F, 19.95F, 28.8F);
            rect(4.5F, 23.8F, 7, 26.35F);
            rect(17.5F, 23.8F, 19.95F, 26.35F);
            kit::Canvas()->AddCircleFilled(At(px(18.45F), py(34.55F)), Px(1.25F), ink);
        }

        constexpr float kRowStep = 30;
        constexpr float kMagickaY = geo::kBarY - kRowStep;
        // The ridden vehicle's bar: the player's under the needs row, the target's this far under its bar.
        constexpr float kVehicleY = geo::kNeedsY + 16, kEnemyVehicleStep = 14;

        void HealthParts(const Health& health, const Palette& colors, float alpha, const Fades& fades) {
            const auto palette = HealthPalette(colors, health);
            fusionui::fo4::hud::Part part(Layout::Health);
            Anchor(Edge::Left);
            const float meter = alpha * fades.hp;
            const auto hud = Fade(palette.hud, meter);
            Field(61, 644, 95, 25, fusionhud::i18n::Text("$FusionHUD_HP", "HP"), hud, Align::Left);
            // RadsBar_mc is right-justified over the end of the bar that radiation took.
            const float rads = Clamp01(health.rads);
            const float hp = std::clamp(Clamp01(health.hp), 0.0F, 1.0F - rads);
            const auto fill = Fade(HealthFillInk(colors, health), meter);
            Fill(geo::MeterFill(geo::kHpX, hp), geo::kBarY, Fade(fill, health.flashOpacity.value_or(1)));
            Fill({geo::MeterFill(geo::kHpX, hp).x1, geo::MeterFill(geo::kHpX, health.Healed()).x1}, geo::kBarY, Fade(fill, 0.5F));
            Fill(geo::MeterFill(geo::kHpX, rads, true), geo::kBarY, Fade(RadsInk(palette), meter * health.radsFlashOpacity.value_or(1)));
            if (health.glow > 0) {
                const auto green = Fade(IM_COL32(142, 229, 57, 255), meter);
                const float end = geo::kHpX + geo::kMeterWidth * std::clamp(health.glow, 0.0F, hp);
                kit::Canvas()->PushClipRect(At(geo::kHpX, geo::kBarY), At(end, geo::kBarY + geo::kMeterHeight), true);
                for (float x = geo::kHpX - 6; x < end; x += 8) Line(x, geo::kBarY + 6, x + 6, geo::kBarY, green, 2);
                kit::Canvas()->PopClipRect();
            }
            Bracket(geo::kHpX, geo::kBarY, hud);
            DotRow(health.dots, health.radiation ? 354 : 306, geo::kBarY + 3, 16, 20, hud);
            // The group's alpha, not the HP bar's: FO4 fades that out while health is full.
            if (health.vehicle >= 0) {
                const auto ink = Fade(colors.hud, alpha);
                Vehicle(78, kVehicleY + 3, 13, ink);
                Fill(geo::MeterFill(geo::kHpX, health.vehicle), kVehicleY, ink);
                Bracket(geo::kHpX, kVehicleY, ink);
            }
            // RadsMeter_mc; FO4 fades it on its own.
            fusionui::fo4::hud::Part radiation(Layout::Radiation);
            Anchor(Edge::Left);
            if (health.radiation) {
                const auto warning = Fade(RadsInk(palette), alpha * fades.rads);
                Icon("hud.rads", geo::kRadsIconX, geo::kRadsIconY, geo::kRadsIconSize, warning);
                const float y = core::hud::styles::MagickaDrawn() ? 610 + kMagickaY - geo::kBarY : 610;
                if (health.radsGained > 0) {
                    Field(69, y, 224.2F, 32, std::format("+{}", health.radsGained), warning, Align::Right);
                    Field(227.8F, y, 301.8F, 32, fusionhud::i18n::Text("$RADS", "RADS"), warning, Align::Left, true, 0.1F);
                }
            }
        }

        void RightParts(const Right& right, const Palette& palette, float alpha, const Fades& fades) {
            const fusionui::styles::ConditionPresentation display(right, true, true);
            fusionui::fo4::hud::Part part(Layout::Weapon);
            Anchor(Edge::Right);
            {
                fusionui::fo4::hud::Part ap(Layout::Ap);
                const auto ink = Fade(ApInk(palette), alpha * fades.ap);
                Field(1188, 644, 1220, 25, fusionhud::i18n::Text("$FusionHUD_AP", "AP"), ink, Align::Left);
                const auto fill = Fade(ink, right.flashOpacity.value_or(1));
                const bars::Mirror mirror;
                Fill(geo::MeterFill(geo::kApX, ApAfterQueue(right), true), geo::kBarY, fill);
                // Optional_mc, left-justified over the end of the bar that fatigue took.
                Fill(geo::MeterFill(geo::kApX, Clamp01(right.fatigue)), geo::kBarY, Fade(RadsInk(palette), alpha * fades.ap));
                for (const auto span : ApCostSpans(right))
                    Fill({geo::kApX + geo::kMeterWidth * (1 - span.to), geo::kApX + geo::kMeterWidth * (1 - span.from)}, geo::kBarY, Fade(fill, 0.5F));
                Bracket(geo::kApX, geo::kBarY, ink);
            }
            const bool condition = right.condition >= 0, heat = right.overheat >= 0;
            const float cndY = geo::kBarY - kRowStep, heatY = geo::kBarY - kRowStep * (condition ? 2.0F : 1.0F);
            const float lift = kRowStep * static_cast<float>(condition + heat);
            // HUDAmmoCounter prints both counts "%03u" over a 44-unit rule.
            if (right.ammo) {
                const auto ink = Fade(palette.hud, alpha * fades.ammo);
                const auto counter = [&](float dx, const std::pair<int, int>& gun) {
                    Field(1167 + dx, 560 - lift, 1219 + dx, 32, std::format("{:03}", std::max(0, gun.first)), ink, Align::Right);
                    Box(1172 + dx, 599 - lift, 44, 2, ink);
                    Field(1167 + dx, 598 - lift, 1219 + dx, 32, std::format("{:03}", std::max(0, gun.second)), ink, Align::Right);
                };
                counter(0, *right.ammo);
                if (right.chambered) Field(1219, 563 - lift, 1255, 19, "+1", ink, Align::Left);
                if (right.leftAmmo) counter(-58, *right.leftAmmo);
                float nameEnd = right.leftAmmo ? 1105.0F : 1163.0F;
                if (!right.equippedArt.empty()) {
                    fusionhud::weaponlayout::Part picture(fusionhud::weaponlayout::Slot::Picture);
                    const float x1 = nameEnd, y0 = 572 - lift, y1 = 624 - lift;
                    nameEnd = screens::hud::ArtEndingAt(right.equippedArt, x1 - 130, y0, x1, y1);
                    ConditionArt(right.equippedArt, 1, nameEnd, y0, x1, y1, ink);
                    nameEnd -= 8;
                }
                Field(nameEnd - 220, 589 - lift, nameEnd, 18, right.ammoName, ink, Align::Right, true, 0, 220);
            }
            if (right.explosives >= 0) {
                fusionui::fo4::hud::Part grenades(fusionui::fo4::hud::LayoutId::Grenades);
                const auto ink = Fade(palette.hud, alpha * fades.explosives);
                ExplosiveIcon(right, 1167.5F, 534 - lift, 28.8F, ink);
                Field(1164, 512.8F - lift, 1216, 32, std::to_string(right.explosives), ink, Align::Right);
                Field(928, 525 - lift, 1148, 18, right.explosiveName, ink, Align::Right, true, 0, 220);
            }
            if (heat) {
                const auto ink = Fade(palette.hud, alpha * fades.overheat);
                Icon("hud.overheat", 1203, heatY + 1, 20, ink);
                Fill(geo::MeterFill(geo::kApX, right.overheat, true), heatY, ink);
                Bracket(geo::kApX, heatY, ink);
            }
            // HUDActiveEffectsWidget: a second row below past its eight clips.
            std::optional<fusionui::fo4::hud::Part> effects(std::in_place, Layout::Effects);
            for (std::size_t i = 0; i < right.effects.size(); ++i) {
                const auto& effect = right.effects[i];
                const int column = static_cast<int>(i % geo::kMaxEffects), row = static_cast<int>(i / geo::kMaxEffects);
                const float x = geo::EffectLeft(column) + geo::kEffectSize / 2;
                const float y = geo::EffectTop(row) + geo::kEffectSize / 2;
                const auto ink = Fade(effect.negative ? WarningInk(palette) : palette.hud, alpha * fades.effects);
                // HUDActiveEffectClip: bUseShadedBackground, 23-unit clip.
                Fo4Shaded(x - geo::kEffectSize / 2, y - geo::kEffectSize / 2, x + geo::kEffectSize / 2, y + geo::kEffectSize / 2, ink);
                Icon(effect.icon, x, y, 18, ink);
                if (effect.remaining >= 0) Box(x - 9, y + 10, 18 * Clamp01(effect.remaining), 1.5F, ink);
                if (effect.count > 1) Text(x + 7, y - 2, 11, std::to_string(effect.count), ink);
            }
            effects.reset();
            if (condition) {
                fusionhud::weaponlayout::Part conditionPart(fusionhud::weaponlayout::Slot::Condition);
                const auto ink = Fade(palette.hud, alpha * fades.condition);
                const float left = geo::kApX - (display.icon ? 34 : 6);
                if (display.text) Field(display.swap ? left - 62 : 1188, cndY - 8, display.swap ? left : 1220, 25,
                                        fusionhud::i18n::Text("$ItemInfo_CND", "CND"), ink, display.swap ? Align::Right : Align::Left, true, 0, display.swap ? 62.0F : 32.0F);
                if (!display.percent.empty()) Field(display.swap ? 1188 : left - 110, cndY - 8, display.swap ? 1266 : left, 22,
                                                    display.percent, ink, display.swap ? Align::Left : Align::Right, false, 0, display.swap ? 78.0F : 110.0F);
                if (display.icon) Weapon(right, geo::kApX - 18, cndY + 2, 22, ink);
                for (const auto& span : screens::hud::ConditionSpans(right, geo::kApX, geo::kApX + geo::kMeterWidth, 6)) {
                    const auto look = screens::hud::ConditionMeter(span.condition);
                    // About the span's middle: the plain fill has no track of its own to measure.
                    const bars::Mirror mirror(bars::WeaponReversed(true) && !span.art, At((span.x0 + span.x1) / 2, cndY).x);
                    if (span.art) {
                        ConditionArt(*span.art, span.condition, span.x0, cndY - 14, span.x1, cndY + 6, ink);
                    } else if (span.threshold > 0 && span.condition <= 1) {
                        fusionui::styles::RightCondition(kit::Canvas(), At(span.x0, cndY), At(span.x1, cndY + geo::kMeterHeight),
                                                       span.condition, span.threshold, ink);
                    } else {
                        Fill({span.x1 - (span.x1 - span.x0) * Clamp01(look.fill), span.x1}, cndY, ink);
                        if (look.overRepaired) {
                            // The over-repair strip, inside the fill's ends.
                            const ImVec4 c = ImGui::ColorConvertU32ToFloat4(ink);
                            const ImU32 strip = ImGui::ColorConvertFloat4ToU32({c.x * 0.49F, c.y * 0.49F, c.z * 0.49F, c.w});  // 51% toward black
                            Box((span.x0 + span.x1) / 2, cndY + 2, (span.x1 - span.x0) / 2 - 2, 2, strip);
                        }
                    }
                }
                Bracket(geo::kApX, cndY, ink);
            }
            fusionui::fo4::hud::Part needsPart(Layout::Needs);
            Anchor(Edge::Left);
            const auto needs = Fade(palette.hud, alpha * fades.needs);
            const auto strained = [&](float value) { return Fade(StrainInk(NeedStrain(value), palette), alpha * fades.needs); };
            Needs("hud.hunger", right.hunger, geo::kHungerX, geo::kNeedsY, strained(right.hunger));
            Needs("hud.thirst", right.thirst, geo::kThirstX, geo::kNeedsY, strained(right.thirst));
            if (right.feral >= 0) {
                Icon("hud.feral", geo::kHungerX, geo::kNeedsY, geo::kNeedIcon, needs);
                const bars::Mirror mirror;
                Meter(geo::kHungerX + 15, geo::kNeedsY - 2, geo::kFeralMeter, 4, right.feral, needs);
            }
            Needs("effect.sleep", SleepFill(right.sleep), right.feral >= 0 ? geo::kSleepAfterFeralX : geo::kSleepX, geo::kNeedsY,
                  Fade(StrainInk(SleepStrain(right.sleep), palette), alpha * fades.needs));
            Needs("hud.hygiene", right.hygiene, geo::kHungerX, geo::kModNeedsY, needs);
            {
                fusionui::fo4::hud::Part readoutsPart(Layout::Readouts);
                // In the needs meters' columns, after hygiene.
                Readouts(right.readouts, (right.hygiene >= 0 ? geo::kThirstX : geo::kHungerX) - 9, geo::kModNeedsY, 15, needs, false, true, geo::kThirstX - geo::kHungerX);
            }
        }

        // `drop` moves it down, under the target's vehicle bar.
        void StealthParts(const Stealth& stealth, const Palette& palette, float alpha, float drop = 0) {
            fusionui::fo4::hud::Part part(Layout::Stealth);
            Anchor(Edge::Center);
            const auto ink = Fade(StealthInk(stealth, palette), alpha);
            Text(geo::kCompassX, FieldTop(129.6F + drop, 20), 20, stealth.text, ink, Align::Center, false);
            const auto brackets = geo::StealthBrackets(TextWidth(20, stealth.text, false), stealth.spread);
            SquareBracket(brackets.x0, geo::kStealthY + drop, true, ink);
            SquareBracket(brackets.x1, geo::kStealthY + drop, false, ink);
        }

        // A row under the bar; the target card and the stealth brackets under it step down for it.
        float VehicleStep(const Enemy& enemy) { return enemy.vehicle >= 0 ? kEnemyVehicleStep : 0.0F; }

        void EnemyParts(const Enemy& enemy, const Palette& palette, float alpha) {
            const float below = VehicleStep(enemy);
            {
                fusionui::fo4::hud::Part part(Layout::Enemy);
                Anchor(Edge::Center);
                const auto ink = Fade(enemy.color ? enemy.color : enemy.hostile ? EnemyInk(palette) : palette.hud, alpha);
                // DisplayText_tf: 25 bold; the legendary star then the skull follow its right edge.
                constexpr float fit = 430;
                const float width = std::min(TextWidth(25, enemy.name), fit);
                Text(geo::kCompassX, FieldTop(30, 25), 25, enemy.name, ink, Align::Center, true, fit);
                float right = geo::EnemyNameRight(width) + 2.7F;
                const int stars = enemy.stars > 0 ? enemy.stars : enemy.legendary ? 1 : 0;
                for (int i = 0; i < stars; ++i, right += geo::kEnemyStarWidth) Icon("legendary.star", right + geo::kEnemyStarWidth / 2, 47, 19, ink);
                float mark = right + (stars > 0 ? geo::kEnemySkullGap : 0) + 8.25F;
                if (enemy.skull) { Icon(enemy.skullIcon, mark, 47, 22, ink); mark += 24; }
                if (enemy.boss) Icon("hud.team.leader", mark, 47, 20, ink);
                if (enemy.level >= 0)
                    Text(geo::kCompassX - (width + 4) / 2 - 4, 39, 16, std::to_string(enemy.level), ink, Align::Right, true);
                if (enemy.trail > enemy.health) Fill(geo::MeterFill(geo::kEnemyX, enemy.trail), geo::kEnemyY, Fade(ink, 0.5F));
                const auto health = geo::MeterFill(geo::kEnemyX, enemy.health);
                if (enemy.preview >= 0) {
                    const auto left = geo::MeterFill(geo::kEnemyX, enemy.preview);
                    Fill(left, geo::kEnemyY, ink);
                    Fill({left.x1, health.x1}, geo::kEnemyY, Fade(ink, DamagePreviewBlink(ImGui::GetTime())));
                } else Fill(health, geo::kEnemyY, ink);
                Bracket(geo::kEnemyX, geo::kEnemyY, ink);
                DotRow(enemy.dots, geo::kEnemyX + geo::kMeterWidth + 10, geo::kEnemyY + 3, 16, 20, ink);
                if (enemy.vehicle >= 0) {
                    const float y = geo::kEnemyY + kEnemyVehicleStep;
                    Vehicle(geo::kEnemyX - 12, y + 3, 12, ink);
                    Fill(geo::MeterFill(geo::kEnemyX, enemy.vehicle), y, ink);
                    Bracket(geo::kEnemyX, y, ink);
                }
                if (!enemy.healthText.empty()) {
                    Text(geo::kCompassX, 74 + below, 15, enemy.healthText, ink, Align::Center);
                    float x = geo::kCompassX - static_cast<float>(enemy.resistances.size()) * 28;
                    for (const auto& resistance : enemy.resistances) {
                        Icon(resistance.icon, x, 106 + below, 16, ink);
                        Text(x + 12, 98 + below, 14, std::to_string(resistance.value), ink);
                        x += 56;
                    }
                }
                // Small enough to clear the stealth brackets under it (geo::kStealthY).
                if (!enemy.weapon.empty())
                    Text(geo::kCompassX, (enemy.resistances.empty() ? 95.0F : 114.0F) + below, 12, enemy.weapon, ink, Align::Center, false, fit);
            }
        }

        void CritParts(const Crit& crit, const Palette& palette, float alpha) {
            fusionui::fo4::hud::Part part(Layout::Crit);
            Anchor(Edge::Center);
            const auto hud = Fade(palette.hud, alpha);
            Field(506, 577, 554, 22, fusionhud::i18n::Text("$CRIT", "CRIT"), hud, Align::Right);
            Fill(geo::MeterFill(geo::kCritX, crit.fill), geo::kCritY, Fade(hud, crit.flashOpacity.value_or(1)));
            Bracket(geo::kCritX, geo::kCritY, hud);
            for (int i = 0; i < crit.maxBanks; ++i)
                Icon(i < crit.banks ? "legendary.star" : "legendary.star.empty", geo::CritStarX(i) + 7.85F, geo::kCritStarY + 7.4F, 15.7F, hud);
        }

        // RolloverWidget: all centred on x 893.
        void RolloverParts(const Hold& hold, const Palette& palette, float alpha) {
            fusionhud::weaponlayout::PromptPart part(hold.progress >= 0);
            Anchor(Edge::Center);
            constexpr float centre = 893, bar = 388;
            const auto ink = Fade(hold.crime ? WarningInk(palette) : palette.hud, alpha);
            Text(centre, FieldTop(374 - 4 - 20 * 1.171875F, 20), 20, hold.title, ink, Align::Center, true, 321);
            const auto keyText = [](const std::string& key) { return key.empty() ? std::string{} : std::string(core::hud::styles::HintKey(key)) + ")"; };
            const auto hintWidth = [&](const std::string& key, std::uint32_t pad, const std::string& action) {
                return (key.empty() ? 0 : KeyWidth(20, keyText(key), pad) + 4) + TextWidth(18, core::inventory::Upper(action), true) + 4;
            };
            float width = hintWidth(hold.key, hold.pad, hold.action);
            if (!hold.secondAction.empty()) width += 20 + hintWidth(hold.secondKey, hold.secondPad, hold.secondAction);
            for (const auto& extra : hold.extra) width += 20 + hintWidth(extra.key, extra.pad, HintAction(extra));
            float x = centre - width / 2;
            const auto hint = [&](const std::string& key, std::uint32_t pad, const std::string& action, float progress = -1) {
                const float start = x;
                if (!key.empty()) {
                    Key(x, FieldTop(bar + 3.5F - 1.5F, 20), 20, keyText(key), pad, ink);
                    x += KeyWidth(20, keyText(key), pad) + 4;
                }
                // Bold capitals, as the container's bar writes them.
                const auto label = core::inventory::Upper(action);
                Text(x, FieldTop(bar + 3.2F, 18), 18, label, ink, Align::Left, true);
                x += TextWidth(18, label, true) + 4;
                if (progress > 0) Box(start, bar + 28, (x - 4 - start) * Clamp01(progress), 2, ink);
                x += 20;
            };
            hint(hold.key, hold.pad, hold.action);
            if (!hold.secondAction.empty()) hint(hold.secondKey, hold.secondPad, hold.secondAction);
            for (const auto& extra : hold.extra) hint(extra.key, extra.pad, HintAction(extra), extra.progress);
            if (hold.progress >= 0) {
                Box(centre - 50, bar + 34, 100 * Clamp01(hold.progress), 4, ink);
                Box(centre - 52, bar + 36, 104, 2, Fade(ink, 0.5F));
            }
        }
    }

    GlassShadow::GlassShadow(float opacity) {
        if (modern::theme::CurrentAppearance().family != modern::theme::Family::Fallout4) return;
        active_ = true;
        opacity_ = std::clamp(opacity, 0.0F, 1.0F);
        text_ = std::exchange(CurrentTextShadow(), TextShadow::None);
        if (opacity_ <= 0) return;
        list_ = kit::Canvas();
        splitter_.Split(list_, 2);
        splitter_.SetCurrentChannel(list_, 1);
    }

    GlassShadow::~GlassShadow() {
        if (!active_) return;
        CurrentTextShadow() = text_;
        if (!list_) return;
        splitter_.SetCurrentChannel(list_, 0);
        const auto& hud = splitter_._Channels[1];
        const auto& display = ImGui::GetIO().DisplaySize;
        // The tap alpha depends only on the vertex's alpha byte: one pow per byte value, not per vertex and tap.
        std::array<ImU32, 256> tapAlpha;
        for (std::size_t ink = 0; ink < tapAlpha.size(); ++ink)
            tapAlpha[ink] = static_cast<ImU32>(geo::ShadowTapAlpha(static_cast<float>(ink) / 255, opacity_) * 255 + 0.5F) << IM_COL32_A_SHIFT;
        for (int k = -geo::kShadowTaps / 2; k <= geo::kShadowTaps / 2; ++k) {
            // The shader samples up-left of each pixel, so the copy lands down-right.
            const ImVec2 offset{display.x * (geo::kShadowX - static_cast<float>(k) * geo::kShadowStep),
                                display.y * (geo::kShadowY - static_cast<float>(k) * geo::kShadowStep)};
            for (const auto& cmd : hud._CmdBuffer) {
                if (cmd.UserCallback || cmd.ElemCount == 0) continue;
                list_->PushClipRect({cmd.ClipRect.x, cmd.ClipRect.y}, {cmd.ClipRect.z, cmd.ClipRect.w});
                list_->PushTexture(cmd.TexRef);
                // Unindexed copies, in whole triangles that stay inside 16-bit indices.
                constexpr int kChunk = 30000;
                for (int from = 0, total = static_cast<int>(cmd.ElemCount); from < total; from += kChunk) {
                    const int count = std::min(kChunk, total - from);
                    list_->PrimReserve(count, count);
                    for (int i = from; i < from + count; ++i) {
                        const auto vertex = list_->VtxBuffer[static_cast<int>(cmd.VtxOffset) + hud._IdxBuffer[static_cast<int>(cmd.IdxOffset) + i]];
                        const auto channel = [&](int shift) {
                            return static_cast<ImU32>(static_cast<float>((vertex.col >> shift) & 0xFF) * geo::kShadowTint) << shift;
                        };
                        const ImU32 tint = channel(IM_COL32_R_SHIFT) | channel(IM_COL32_G_SHIFT) | channel(IM_COL32_B_SHIFT) |
                                           tapAlpha[(vertex.col >> IM_COL32_A_SHIFT) & 0xFF];
                        list_->PrimVtx({vertex.pos.x + offset.x, vertex.pos.y + offset.y}, vertex.uv, tint);
                    }
                }
                list_->PopTexture();
                list_->PopClipRect();
            }
        }
        splitter_.Merge(list_);
    }

    void HealthGroup(const Health& health, const Palette& palette, float alpha, const Fades& fades) {
        HealthParts(health, palette, alpha, fades);
    }

    void RightGroup(const Right& right, const Palette& palette, float alpha, const Fades& fades) {
        RightParts(right, palette, alpha, fades);
    }

    namespace {
        ImVec2 CompassFoot(const Compass& compass, float position) {
            if (compass.dial) return fusionhud::helmetdial::Foot(*compass.dial, position, At, {640, 360});
            return {geo::CompassX(position), geo::kCompassY};
        }
    }

    void CompassGroup(const Compass& compass, const Palette& palette, float alpha, bool insideArea, bool, float areaAge) {
        fusionui::fo4::hud::Part part(Layout::Compass);
        Anchor(Edge::Center);
        const auto hud = Fade(palette.hud, alpha);
        if (!compass.dial) {
            constexpr float line = geo::kCompassY;
            // CompassBGHolder_mc (shape 582): a 300 x 22 strip over the rule; vanilla reads it as a faint dark shadow, not tinted ink.
            Fo4Shaded(geo::kCompassX - 150, line - 22, geo::kCompassX + 150, line, Fade(IM_COL32_BLACK, alpha), geo::kCompassShadeShare);
            // CompassBar_mc (shape 591): the 304-unit rule with 8-unit end posts.
            Box(geo::kCompassX - 152, line - 2, 304, 2, hud);
            Box(geo::kCompassX - 152, line - 8, 2, 6, hud);
            Box(geo::kCompassX + 150, line - 8, 2, 6, hud);
            // DirectionMarkerWidgets: 2x7 tick, letter 19 bold.
            static constexpr const char* letters[]{"N", "E", "S", "W"};
            for (int i = 0; i < 4; ++i)
                if (const auto x = geo::DirectionX(compass.heading, static_cast<float>(i) * 90.0F)) {
                    Box(*x - 1, line + 0.1F, 2, 7, hud);
                    Field(*x - 32, line + 3.8F, *x + 32, 19, letters[i], hud, Align::Center);
                }
        }
        for (const auto& marker : compass.markers) {
            const auto [x, line] = CompassFoot(compass, marker.position);
            const auto ink = Fade(CompassInk(marker, palette), alpha * marker.alpha * UndiscoveredAlpha(marker));
            const auto kind = marker.frame.empty() ? (marker.icon == "compass.enemy" ? geo::Marker::Enemy
                                                      : marker.isLocation             ? geo::Marker::Location
                                                                                      : geo::Marker::Quest)
                                                   : geo::MarkerOf(marker.frame);
            if (const auto mark = CompassMarkKey(marker); !mark.empty()) {
                const float size = marker.pet ? 14.0F : kind == geo::Marker::QuestDoor ? 38.5F : 35.0F;
                icons::Draw(kit::Canvas(), mark, At(x, marker.pet ? line - 15 : line - size / 2), Px(size), ink);
            } else switch (kind) {
                case geo::Marker::Quest: Pin(x, line, false, ink); break;
                case geo::Marker::PlayerSet: Pin(x, line, true, ink); break;
                case geo::Marker::QuestDoor: DoorPin(x, line, ink); break;
                case geo::Marker::Recon:
                case geo::Marker::EnemyTargeted: Diamond(x, line - 15, ink); break;
                case geo::Marker::Enemy: Box(x - 3, line - 18, 6, 6, ink); break;
                // ScaleToHeight by distance onto the rule: `scale` is the engine's icon height over fCompMarkerHeight (30).
                case geo::Marker::Location:
                    if (marker.frame == "Corpse") {
                        constexpr auto style = fusionhud::hudrules::CompassStyle::kFo4;
                        MarkerIcon(marker.icon, x, line - 15, fusionhud::hudrules::CompassSizes(style).icon * fusionhud::hudrules::CorpseMarkerScale(style), ink);
                    } else
                        MarkerIcon(marker.icon, x, line - 2 - 15 * marker.scale, 30 * marker.scale, ink);
                    break;
            }
            const auto look = geo::LookOf(kind);
            if (marker.height != 0 && std::isfinite(look.chevronAbove))
                Chevron(x, line + (marker.height > 0 ? look.chevronAbove : look.chevronBelow), marker.height > 0, ink);
        }
        CompassLabels(compass, palette, alpha);
        // On the helmet's dial the caption goes under its scale.
        const ImVec2 caption = compass.dial ? CompassFoot(compass, 0) : ImVec2{geo::kCompassX, 674};
        Text(caption.x, caption.y + 19, 14, fusionhud::i18n::Text("$FusionHUD_InsideObjectiveArea", "INSIDE OBJECTIVE AREA"), Fade(hud, AreaCaptionAlpha(insideArea, areaAge)), Align::Center);
    }

    // Distance_tf: 16 regular, -1 tracking; a second row stacks above when texts collide.
    void CompassLabels(const Compass& compass, const Palette& palette, float alpha) {
        fusionui::fo4::hud::Part part(Layout::Compass);
        Anchor(Edge::Center);
        constexpr float size = 16, tracking = -1;
        const auto x = [&](const CompassMarker& marker) { return CompassFoot(compass, marker.position).x; };
        const auto width = [&](const CompassMarker& marker, const std::string& text) {
            return TextWidth(size, text, false, tracking) + CompassArrowWidth(marker, size) + static_cast<float>(marker.titleStars) * 13.0F;
        };
        CompassTexts(compass.markers, x, width, [&](const CompassMarker& marker, const std::string& text, int row) {
            const auto ink = Fade(CompassInk(marker, palette), alpha * marker.alpha * UndiscoveredAlpha(marker));
            const auto kind = geo::MarkerOf(marker.frame);
            const auto look = geo::LookOf(kind == geo::Marker::Location ? geo::Marker::Quest : kind);
            const float top = std::isfinite(look.textTop) ? (marker.height < 0 ? look.textTopBelow : look.textTop) : -54.1F;
            const float y = FieldTop(CompassFoot(compass, marker.position).y + top, size) - static_cast<float>(row) * 17, left = x(marker) - width(marker, text) / 2;
            Text(left, y, size, text, ink, Align::Left, false, 0, tracking);
            const float after = left + TextWidth(size, text, false, tracking);
            CompassArrow(kit::Canvas(), [](float px, float py) { return At(px, py); }, after, y + 9, size, marker.arrow, compass.chevrons, ink);
            for (int i = 0; i < marker.titleStars; ++i)
                Icon("legendary.star", after + CompassArrowWidth(marker, size) + 7 + static_cast<float>(i) * 13, y + 9, 12, ink);
        });
    }

    void QuestTracker(const std::vector<Quest>& quests, const Palette& palette, float alpha) {
        fusionui::fo4::hud::Part part(Layout::Quests);
        Anchor(Edge::Right);
        const auto ink = core::hud::styles::QuestTrackerInk(palette.hud, alpha);
        const auto hud = ink.title;
        float y = BelowClock(true, 78);
        for (std::size_t i = 0; i < quests.size(); ++i) {
            const auto& quest = quests[i];
            if (i > 0 && quests[i - 1].event && !quest.event) {
                Line(850, y - 7, 1216, y - 7, Fade(hud, 0.5F));
                y += 6;
            }
            if (!quest.event) QuestMark(quest, 1229, y + 12, 17, hud);
            y = Wrapped(1216, y, 19, 370, quest.title, hud, true);
            y = QuestTimer(1216, y, 15, 370, quest.timer, ink.objective, WarningInk(palette), Align::Right);
            for (const auto& objective : quest.objectives) y = ObjectiveRow(1216, y, 16, 370, objective, ink.objective, WarningInk(palette), Align::Right);
            y += 13;
        }
    }

    void StealthBrackets(const Stealth& stealth, const Palette& palette, float alpha) { StealthParts(stealth, palette, alpha); }

    void EnemyGroup(const Enemy& enemy, const Palette& palette, float alpha) { EnemyParts(enemy, palette, alpha); }

    void MagickaBar(const Magicka& magicka, const Palette& palette, float alpha) {
        fusionui::fo4::hud::Part part(Layout::Magicka);
        core::hud::styles::MarkMagicka();
        Anchor(Edge::Left);
        const float shown = alpha * magicka.alpha;
        const auto hud = Fade(palette.hud, shown);
        Field(61, 644 + kMagickaY - geo::kBarY, 95, 25, magicka.label.empty() ? "MP" : magicka.label, hud, Align::Left, true, 0, 34);
        Fill(geo::MeterFill(geo::kHpX, magicka.fill), kMagickaY, Fade(MagickaInk(magicka, hud), magicka.flashOpacity.value_or(1)));
        Bracket(geo::kHpX, kMagickaY, hud);
    }

    void CritMeter(const Crit& crit, const Palette& palette, float alpha) { CritParts(crit, palette, alpha); }

    void EncounterBar(const Encounter& encounter, const Palette& palette, float alpha, int row, float drop) {
        fusionui::fo4::hud::Part part(Layout::Encounter);
        Anchor(Edge::Center);
        const auto ink = Fade(EnemyInk(palette), alpha);
        // Under FO4's stealth meter (y 128..160), `drop` with it; further bars stack downward.
        const float dy = 40.0F * static_cast<float>(row) + drop;
        Icon(encounter.icon, 426, 192 + dy, 22, ink);
        Text(640, 170 + dy, 19, encounter.name, ink, Align::Center, true, 400);
        Meter(450, 197 + dy, 380, 6, encounter.health, ink);  // clear of the quest tracker's divider (~850)
    }

    // XPMeter_mc: "+" and the gain (30 regular) over "XP" (25 bold) and its bar; LeveUpTextClip types after the gain.
    void ExperienceMeter(const Experience& xp, const Palette& palette, float alpha) {
        fusionui::fo4::hud::Part part(Layout::Experience);
        // Its own slot in the quest group (ObjectiveUpdates_mc drops 65 under XPMeter_mc while it shows), not over the messages.
        if (alpha > 0) ReserveNotice(xp.hint.empty() ? 361.0F : 382.0F, NoticeGroup::Quest);
        Anchor(Edge::Left);
        const auto hud = Fade(palette.hud, alpha);
        // XPMeter_mc has no level number; a level reached without XP (setlevel) has no gain to count.
        if (xp.gained > 0) {
            Field(62, 308, 81, 30, "+", hud, Align::Left, false);
            Field(80, 308, 192, 30, std::to_string(xp.gained), hud, Align::Left, false);
        }
        Field(62, 336, 96, 25, "XP", hud, Align::Left);
        Fill(geo::MeterFill(geo::kHpX, fusionui::screens::hud::RollExperience(xp.from, xp.to, xp.age).fill), 344, hud);
        Bracket(geo::kHpX, 344, hud);
        if (xp.levelUp) {
            Field(188, 308, 328, 30, fusionhud::i18n::Text("$LEVEL UP", "LEVEL UP"), hud, Align::Left, false);
            // XPMeter_mc has no Vault Boy: a level-up is LeveUpTextClip alone.
            if (!xp.hint.empty()) PadText(62, 358, 16, xp.hint, hud);
        }
    }

    void HoldPrompt(const Hold& hold, const Palette& palette, float alpha) { RolloverParts(hold, palette, alpha); }

    void CrosshairGroup(const Crosshair& crosshair, const Palette& palette, float alpha) {
        // FO4's HUDMenu plays the baked CrosshairClips_mc on its 720p stage.
        Anchor(Edge::Center);
        const auto parts = OwnParts(crosshair, ReticleNow(crosshair));
        const auto centre = At(640, 360);
        StyleShadow(alpha, [&](ImVec2 offset, ImU32 tint) {
            ReticleParts(kit::Canvas(), {centre.x + offset.x, centre.y + offset.y}, Px(1.0F / 1.5F), parts, tint);
        });
        ReticleParts(kit::Canvas(), centre, Px(1.0F / 1.5F), parts, Fade(crosshair.hostile ? EnemyInk(palette) : palette.hud, alpha));
        ReticleArt(crosshair, palette, alpha, 80 / 1.5F, "", "", "", "",
                   [](const core::hud::ReticleLayer&, ImU32, const core::hud::ReticleFrame&) { return true; });
    }

    void Draw(const Frame& frame, const Palette& palette) {
        const float alpha = frame.alpha;
        const auto& fades = frame.fades;
        if (frame.magicka && !frame.powerArmor) fusionui::styles::fo4::MagickaBar(*frame.magicka, palette, alpha * fades.magicka);
        if (!frame.powerArmor) HealthParts(frame.health, palette, alpha, fades);
        if (!frame.powerArmor) RightParts(frame.right, palette, alpha, fades);
        else if (const auto [right, armored] = PowerArmorEffects(frame.right, fades); !right.effects.empty()) RightParts(right, palette, alpha, armored);
        fusionui::styles::fo4::CompassGroup(frame.compass, CompassPalette(frame.compass, palette), alpha * fades.compass, frame.insideArea, frame.powerArmor, frame.areaAge);
        fusionui::styles::fo4::QuestTracker(frame.quests, palette, alpha * fades.quests);
        if (frame.enemy) EnemyParts(*frame.enemy, palette, alpha * fades.enemy);
        const float drop = frame.enemy ? VehicleStep(*frame.enemy) : 0.0F;
        if (frame.stealth) StealthParts(*frame.stealth, palette, alpha * fades.stealth, drop);
        if (frame.crit) CritParts(*frame.crit, palette, alpha * fades.crit);
        for (int row = 0; row < static_cast<int>(frame.encounters.size()); ++row)
            fusionui::styles::fo4::EncounterBar(frame.encounters[row], palette, alpha, row, drop);
        if (frame.xp) fusionui::styles::fo4::ExperienceMeter(*frame.xp, palette, alpha * fades.xp);
        if (frame.hold) RolloverParts(*frame.hold, palette, alpha * (frame.hold->progress >= 0 ? 1.0F : fades.rollover));
    }
}
