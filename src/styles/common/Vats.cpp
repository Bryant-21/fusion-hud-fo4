#include "styles/common/Vats.h"
#include "styles/BarDirection.h"
#include "styles/common/MenuParts.h"
#include "lockterm/core/LockTerm.h"
#include "styles/fo76/HudOverlays.h"
#include "vats/core/VatsRules.h"
#include "fusionui/fo76/Theme.h"
#include "hud/UiText.h"

#include <array>
#include <format>

namespace fusionhud::vats {
    namespace {
        using namespace menuparts;
        namespace screen = fusionui::screens::hud;
        namespace bars = fusionui::styles::bars;

        // lowest: the highest the part's point may sit, so its label stays under the Awareness bar.
        ImVec2 Point(const Limb& limb, float lowest) {
            const auto& display = ImGui::GetIO().DisplaySize;
            const auto stage = fusionui::fo4::hud::ScreenToStage({limb.at.x * display.x, limb.at.y * display.y});
            return {stage.x / Scale(), std::max(stage.y / Scale(), lowest)};
        }

        bool AwarenessShown(const View& view) { return !view.playback && !(view.resistances.empty() && view.level.empty()); }

        // A target close to the camera puts its head part up where the bar sits; the bar stays put and the parts drop
        // under it.
        float UnderAwareness(const View& view, float barTop, float barHeight, float labelAbove) {
            return AwarenessShown(view) ? barTop + barHeight + 6 + labelAbove : 0.0F;
        }

        std::string Upper(std::string text) {
            // ASCII only: std::toupper follows the C locale, which another plugin can set to a code page that rewrites UTF-8.
            for (auto& c : text)
                if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
            return text;
        }

        std::string Percent(int chance) { return chance < 0 ? std::string{} : std::format("{}%", chance); }

        // FO4's "[ ]" pair (shapes 6, 11, 83).
        void Brackets(float x0, float y0, float x1, float y1, float stroke, float cap, ImU32 ink) {
            for (const float side : {x0, x1 - stroke}) {
                const float foot = side == x0 ? x0 : x1 - cap;
                Box(side, y0, stroke, y1 - y0, ink);
                Box(foot, y0, cap, stroke, ink);
                Box(foot, y1 - stroke, cap, stroke, ink);
            }
        }

        std::vector<fusionui::fo4::Hint> PadHints(const std::vector<Hint>& hints) {
            std::vector<fusionui::fo4::Hint> out;
            for (const auto& hint : hints) out.push_back({PadFor(hint.key), hint.key.c_str(), hint.label.c_str(), hint.enabled, hint.flashing});
            return out;
        }

        // The fo76 style shows the hint as a HUD prompt on the HUD's own bar (Fallout76 below).
        void HintBar(const View& view, ImU32 ink) { ScreenHints(PadHints(view.hints), ink, false); }

        void Clover(float x, float y, float r, ImU32 ink) {
            auto* list = fusionui::fo4::Canvas();
            for (const auto [dx, dy] : {std::pair{-1.0F, -1.0F}, {1.0F, -1.0F}, {-1.0F, 1.0F}, {1.0F, 1.0F}})
                list->AddCircleFilled(At(x + dx * r * 0.75F, y + dy * r * 0.75F), Px(r * 0.72F), ink, 20);
            Line(x, y, x + r * 0.6F, y + r * 2.2F, ink, 2);
        }

        void Fo4Limb(const Limb& limb, bool selected, float age, ImU32 hud, float barBottom) {
            const bool health = limb.health < 1 || limb.queued > 0 || selected;
            // Only TintedContainer flashes: the chance, bar, name and info bracket, not the queued brackets.
            const auto ink = Fade(hud, selected ? Fo4Pulse(age) : 1.0F);
            const auto chance = limb.chance < 0 ? std::string{} : std::to_string(limb.chance);
            const auto name = Upper(limb.name);
            const float content = std::max({TextWidth(22, chance), health ? 32.05F : 0.0F, selected ? TextWidth(16, name) : 0.0F});
            const auto box = Fo4PartBox(selected, health, content);
            const auto p = Point(limb, barBottom > 0 ? barBottom - box.top + (limb.queued > 0 ? 5.25F : 0.0F) : 0.0F);
            const float x = p.x - 0.4F;
            // VATSMenu turns the shaded background on for the part info.
            frames::Fo4Shaded(x - box.width / 2, p.y + box.top, box.width, box.bottom - box.top, ink);
            Brackets(x - box.width / 2, p.y + box.top, x + box.width / 2, p.y + box.bottom, 1.45F, 11, ink);
            if (selected) Text(x, p.y + kNameTop + 2, 16, name, ink, Align::Center, true, 118);
            if (health) {
                const float left = x - 15.8F, top = p.y + kHealthTop;
                fusionui::fo4::Canvas()->AddRect(At(left, top), At(left + 32.05F, top + 11.05F), ink, 0, 0, Px(1));
                Box(left + 0.8F, top, 30.65F * std::clamp(limb.health, 0.0F, 1.0F), 11.05F, ink);
            }
            Text(x, p.y + kChanceTop + 2, 22, chance, ink, Align::Center, true);
            // TargetBracketsInstance: frame n adds an upright 6 units further out per extra queued shot.
            if (limb.queued > 0) {
                const float half = box.width / 2 + 7.4F, top = p.y + box.top - 5.25F, bottom = p.y + box.bottom + 5.25F;
                Brackets(x - half, top, x + half, bottom, 3.15F, 9.7F, hud);
                for (int extra = 1; extra < limb.queued; ++extra) {
                    const float out = half + 6.0F * static_cast<float>(extra);
                    Brackets(x - out, top, x + out, bottom, 3.15F, 4.75F, hud);
                }
            }
        }

        // ResistancesInstance (570, 90): "LEVEL" and the level, then each damage icon and value 14 apart, bracketed and
        // centred on the stage.
        void Fo4Resistances(const View& view, ImU32 ink, float y = 90) {
            if (view.resistances.empty() && view.level.empty()) return;
            std::vector<float> widths;
            float total = 96.5F;
            for (const auto& entry : view.resistances) {
                widths.push_back(17.9F + (entry.immune ? 16.0F : TextWidth(18, entry.text)));
                total += widths.back() + 14;
            }
            const float x0 = Width() / 2 - total / 2;
            // VATSMenu turns the shaded background on for the resistances.
            frames::Fo4Shaded(x0, y, total, 30.5F, ink);
            Text(x0 + 62, y + 5.5F, 18, fusionhud::i18n::Text("$LEVEL", "LEVEL"), ink, Align::Right, true);
            Text(x0 + 66, y + 5.5F, 18, view.level, ink, Align::Left, true);
            float x = x0 + 96.5F;
            for (std::size_t i = 0; i < view.resistances.size(); ++i) {
                const auto& entry = view.resistances[i];
                Icon(entry.icon, x + 7.3F, y + 14.3F, 15, ink);
                if (entry.immune) {
                    fusionui::fo4::Canvas()->AddCircle(At(x + 28.7F, y + 14.8F), Px(6), ink, 16, Px(1.5F));
                    Line(x + 24.5F, y + 19, x + 33, y + 10.6F, ink, 1.5F);
                } else Text(x + 17, y + 5.5F, 18, entry.text, ink, Align::Left, true);
                x += widths[i] + 14;
            }
            Brackets(x0, y, x0 + total, y + 30.5F, 3.15F, 9.7F, ink);
        }

        void CriticalPrompt(const View& view, ImU32 ink, std::string_view word, float y, float size) {
            if (view.criticalApplied) Text(Width() / 2, y - 24, size * 1.4F, word, ink, Align::Center, true);
            else if (view.criticalReady) Text(Width() / 2, y, size, word, Fade(ink, screen::VatsPulse(view.age)), Align::Center, true);
            if (view.lucky) Clover(Width() / 2, y - 40, 9, ink);
        }

        void Fallout4(const View& view, ImU32 ink) {
            const float barBottom = UnderAwareness(view, 90, 30.5F, 0);
            for (std::size_t i = 0; i < view.limbs.size(); ++i)
                if (view.limbs[i].visible) Fo4Limb(view.limbs[i], static_cast<int>(i) == view.selected, view.age, ink, barBottom);
            if (!view.playback) Fo4Resistances(view, ink);
            CriticalPrompt(view, ink, fusionhud::i18n::Text("$FusionHUD_CriticalCaps", "CRITICAL"), 556, 26);
            HintBar(view, ink);
        }

        void Fallout76(const View& view, ImU32 ink) {
            if (!view.playback) {
                // 72: the selected part's name above its plate.
                screen::VatsOverlay overlay{.selected = view.selected, .critical = view.criticalReady, .age = view.age, .hintBar = false,
                                            .top = UnderAwareness(view, 124, 30.5F, 0) * Scale() + (AwarenessShown(view) ? 72.0F : 0.0F)};
                const auto& display = ImGui::GetIO().DisplaySize;
                for (const auto& limb : view.limbs)
                    overlay.parts.push_back({fusionui::fo4::hud::ScreenToStage({limb.at.x * display.x, limb.at.y * display.y}), limb.name,
                                             std::max(limb.chance, 0), limb.health, limb.visible});
                screen::Palette palette;
                palette.hud = ink;
                fusionui::fo76::hud::VatsLabels(overlay, palette, 1.0F);
                // FO4's queued shots ride under each plate.
                const auto anchors = screen::VatsLayout(overlay.parts, overlay.top);
                for (std::size_t i = 0; i < view.limbs.size(); ++i)
                    if (view.limbs[i].visible && view.limbs[i].queued > 0)
                        Text(anchors[i].x / Scale(), anchors[i].y / Scale() + 16, 15, std::format("x{}", view.limbs[i].queued), ink, Align::Center, true);
                // FO4's level and resistances, under the fo76 style's enemy block (kFo76EnemyBlockBottom 182 on the
                // 1080 stage).
                Fo4Resistances(view, ink, 124);
            }
            fusionui::fo76::HintBar(PadHints(view.hints), 928.0F, 960.0F, ink, 1.0F, true, false);
            CriticalPrompt(view, ink, fusionhud::i18n::Text("$FusionHUD_CriticalCaps", "CRITICAL"), 556, 24);
        }

        void SkyrimLimb(const Limb& limb, bool selected, float age, ImU32 hud, float lowest) {
            const auto p = Point(limb, lowest);
            const auto ink = Fade(hud, selected ? screen::VatsPulse(age) : 0.7F);
            if (selected) Text(p.x, p.y - 44, 17, lockterm::TitleCase(limb.name), ink, Align::Center, false, 160);
            Text(p.x, p.y - 22, selected ? 24.0F : 19.0F, Percent(limb.chance), ink, Align::Center, false);
            const float half = selected ? 46.0F : 34.0F;
            Line(p.x - half, p.y + 8, p.x + half, p.y + 8, Fade(ink, 0.6F));
            frames::Diamond(p.x - half, p.y + 8, 3, ink);
            frames::Diamond(p.x + half, p.y + 8, 3, ink);
            if (limb.health < 1 || selected) Meter(p.x - half + 6, p.y + 13, 2 * half - 12, 3, limb.health, ink);
            for (int i = 0; i < limb.queued; ++i)
                frames::Diamond(p.x + (static_cast<float>(i) - (limb.queued - 1) / 2.0F) * 10, p.y + 24, 3.5F, hud);
        }

        void StarfieldLimb(const Limb& limb, bool selected, float age, ImU32 hud, float lowest) {
            const auto p = Point(limb, lowest);
            const auto ink = Fade(hud, selected ? screen::VatsPulse(age) : 0.8F);
            const float w = selected ? 96.0F : 78.0F, h = 34;
            frames::Panel(p.x - w / 2, p.y - h / 2, w, h, ink);
            Text(p.x + 4, TextTop(p.y - h / 2, h, 21), 21, Percent(limb.chance), ink, Align::Center, true);
            if (selected) Text(p.x - w / 2, p.y - h / 2 - 18, 12, Upper(limb.name), ink, Align::Left, true, w + 40, 1.5F);
            if (limb.health < 1 || selected) Box(p.x - w / 2 + 3, p.y + h / 2 - 3, (w - 3) * std::clamp(limb.health, 0.0F, 1.0F), 3, ink);
            if (limb.queued > 0) Text(p.x + w / 2 + 6, p.y - h / 2, 13, std::format("x{}", limb.queued), hud, Align::Left, true);
        }

        void ClassicLimb(const Limb& limb, bool selected, ImU32 ink, float lowest) {
            const auto p = Point(limb, lowest);
            const float w = 104, h = 46, x = p.x - w / 2, y = p.y - h / 2;
            Shadowed([&] {
                if (selected) Highlight({x, y, w, h}, ink);
                else frames::Panel(x, y, w, h, Fade(ink, 0.8F));
                Text(p.x, y + 4, 15, lockterm::TitleCase(limb.name), ink, Align::Center, false, w - 10);
                Text(p.x, y + 19, 19, Percent(limb.chance), ink, Align::Center, false);
                if (limb.health < 1 || selected) Meter(x + 8, y + h - 5, w - 16, 3, limb.health, ink);
                if (limb.queued > 0) Text(x + w - 4, y + 2, 13, std::format("x{}", limb.queued), ink, Align::Right, false);
            });
        }

        void ResistancePanel(const View& view, ImU32 ink, bool title, float y) {
            if (!AwarenessShown(view)) return;
            const std::string immune = title ? fusionhud::i18n::Text("$FusionHUD_Immune", "Immune") : fusionhud::i18n::Text("$FusionHUD_ImmuneCaps", "IMMUNE");
            const auto text = [&](const Resistance& entry) { return entry.immune ? immune : entry.text; };
            const std::string level = std::vformat(title ? fusionhud::i18n::Text("$FusionHUD_LevelNumber", "Level {}") : fusionhud::i18n::Text("$FusionHUD_LevelNumberCaps", "LEVEL {}"),
                                                   std::make_format_args(view.level));
            float total = 24 + TextWidth(16, level, false);
            for (const auto& entry : view.resistances) total += 26 + TextWidth(16, text(entry), false);
            const float x0 = Width() / 2 - total / 2;
            Shadowed([&] {
                frames::Panel(x0, y, total, 30, ink);
                Text(x0 + 12, TextTop(y, 30, 16, false), 16, level, ink, Align::Left, false);
                float x = x0 + 24 + TextWidth(16, level, false);
                for (const auto& entry : view.resistances) {
                    Icon(entry.icon, x + 8, y + 15, 15, ink);
                    Text(x + 20, TextTop(y, 30, 16, false), 16, text(entry), ink, Align::Left, false);
                    x += 26 + TextWidth(16, text(entry), false);
                }
            });
        }

        std::string Zoom(float zoom) { return zoom > 0 ? std::format("{:.1f}x", zoom) : std::string{}; }

        void ScopeHint(const Scope& scope, ImU32 ink, bool centred) {
            if (!scope.hintShown) return;
            const std::array<fusionui::fo4::Hint, 1> hints{{{PadFor(scope.hold.key), scope.hold.key.c_str(), scope.hold.label.c_str(),
                                                             scope.hold.enabled, scope.hold.flashing}}};
            if (centred) Hints(hints, 676, ink, false);
            else Hints(hints, 676, ink, false, Width() - 40, fusionui::fo4::Align::Right);
        }
    }

    void Draw(const View& view) {
        const auto ink = fusionui::fo76::theme::MenuInk();
        switch (FamilyNow()) {
        case Family::Fallout76: Fallout76(view, ink); break;
        case Family::Skyrim:
            for (std::size_t i = 0; i < view.limbs.size(); ++i)
                if (view.limbs[i].visible)
                    SkyrimLimb(view.limbs[i], static_cast<int>(i) == view.selected, view.age, ink,
                               UnderAwareness(view, 36, 30, static_cast<int>(i) == view.selected ? 44.0F : 22.0F));
            ResistancePanel(view, ink, true, 36);
            CriticalPrompt(view, ink, fusionhud::i18n::Text("$FusionHUD_CriticalStrike", "Critical Strike"), 556, 26);
            HintBar(view, ink);
            break;
        case Family::Starfield:
            for (std::size_t i = 0; i < view.limbs.size(); ++i)
                if (view.limbs[i].visible)
                    StarfieldLimb(view.limbs[i], static_cast<int>(i) == view.selected, view.age, ink,
                                  UnderAwareness(view, 84, 30, static_cast<int>(i) == view.selected ? 35.0F : 17.0F));
            ResistancePanel(view, ink, false, 84);
            CriticalPrompt(view, ink, fusionhud::i18n::Text("$FusionHUD_CriticalCaps", "CRITICAL"), 556, 24);
            HintBar(view, ink);
            break;
        case Family::Fallout3:
        case Family::NewVegas:
            for (std::size_t i = 0; i < view.limbs.size(); ++i)
                if (view.limbs[i].visible) ClassicLimb(view.limbs[i], static_cast<int>(i) == view.selected, ink, UnderAwareness(view, 84, 30, 23));
            ResistancePanel(view, ink, true, 84);
            Shadowed([&] { CriticalPrompt(view, ink, fusionhud::i18n::Text("$FusionHUD_CriticalExclaim", "Critical!"), 556, 26); });
            HintBar(view, ink);
            break;
        default: Fallout4(view, ink); break;
        }
    }

    void DrawScope(const Scope& scope) {
        const auto ink = fusionui::fo76::theme::MenuInk();
        const float cx = Width() / 2;
        switch (FamilyNow()) {
        case Family::Fallout76: {
            // Holding the breath spends AP, so the HUD's own AP bar shows it; without that bar one like it stands at its place.
            // The hint sits on the hint bar's line.
            if (!scope.hudAp) {
                {
                    const bars::Mirror mirror;
                    Meter(Width() - 287, 666, 209, 9, scope.breath, ink);
                }
                Text(Width() - 70, 662, 12, fusionhud::i18n::Text("$FusionHUD_AP", "AP"), ink, Align::Left, true);
            }
            Text(Width() - 287, 646, 13, Upper(Zoom(scope.zoom)), Fade(ink, 0.85F), Align::Left, true);
            if (scope.hintShown) {
                const std::array<fusionui::fo4::Hint, 1> hints{{{PadFor(scope.hold.key), scope.hold.key.c_str(), scope.hold.label.c_str()}}};
                fusionui::fo76::HintBar(hints, 928.0F, 960.0F, ink, 1.0F, true, false);
            }
            break;
        }
        case Family::Skyrim:
            // Clear of the health bar, which stays up through a scope.
            Line(cx - 110, 600, cx + 110, 600, Fade(ink, 0.6F));
            frames::Diamond(cx - 110, 600, 3, ink);
            frames::Diamond(cx + 110, 600, 3, ink);
            {
                const bars::Mirror mirror;
                Meter(cx - 100, 605, 200, 4, scope.breath, ink);
            }
            Text(cx, 572, 18, Zoom(scope.zoom), ink, Align::Center, false);
            ScopeHint(scope, ink, false);
            break;
        case Family::Starfield:
            frames::Panel(cx - 110, 606, 220, 44, ink);
            Text(cx - 96, 612, 11, fusionhud::i18n::Text("$FusionHUD_ZoomCaps", "ZOOM"), Fade(ink, 0.7F), Align::Left, true, 0, 1.5F);
            Text(cx + 96, 610, 18, Upper(Zoom(scope.zoom)), ink, Align::Right, true);
            Text(cx - 96, 630, 11, "O2", Fade(ink, 0.7F), Align::Left, true, 0, 1.5F);
            {
                const bars::Mirror mirror;
                Meter(cx - 70, 634, 166, 4, scope.breath, ink);
            }
            ScopeHint(scope, ink, false);
            break;
        case Family::Fallout3:
        case Family::NewVegas:
            Shadowed([&] {
                Text(cx - 120, 618, 19, fusionhud::i18n::Text("$FusionHUD_AP", "AP"), ink, Align::Left, false);
                {
                    const bars::Mirror mirror;
                    for (int tick = 0; tick < 30; ++tick)
                        Box(cx - 90 + static_cast<float>(tick) * 7, 622, 5, 14,
                            Fade(ink, static_cast<float>(tick) < scope.breath * 30 ? 1.0F : 0.18F));
                }
                Text(cx + 124, 618, 19, Zoom(scope.zoom), ink, Align::Left, false);
            });
            // The ammo count stays up in the corner.
            ScopeHint(scope, ink, true);
            break;
        default:
            Text(cx - 110, 628, 18, fusionhud::i18n::Text("$FusionHUD_AP", "AP"), ink, Align::Right);
            {
                const bars::Mirror mirror(bars::g_reverse, At(cx, 633).x);
                Box(cx - 100 + 200 * (1 - std::clamp(scope.breath, 0.0F, 1.0F)), 633, 200 * std::clamp(scope.breath, 0.0F, 1.0F), 6, ink);
            }
            // Bracket_mc: 2-unit posts 8 tall at both ends of the fill, joined under it.
            Box(cx - 102, 633, 2, 8, ink);
            Box(cx + 100, 633, 2, 8, ink);
            Box(cx - 102, 640, 204, 1, ink);
            Text(cx + 108, 628, 18, Upper(Zoom(scope.zoom)), ink, Align::Left);
            ScopeHint(scope, ink, true);
            break;
        }
    }
}
