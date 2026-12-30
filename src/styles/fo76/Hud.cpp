#include "styles/WeaponPart.h"
#include "styles/BarDirection.h"
#include "styles/ConditionPresentation.h"
#include "styles/RightCondition.h"
#include "styles/fo76/Hud.h"
#include "styles/fo76/HudExtras.h"
#include "core/HudStyles.h"
#include "core/Fo76Markers.h"
#include "hud/HudRules.h"
#include "core/HudAnim.h"
#include "core/OverlayStyles.h"
#include "styles/fo76/HudWidgets.h"
#include "styles/HudWidgets.h"
#include "hud/UiText.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>

namespace fusionui::fo76::hud {
    namespace {
        using fo4::hud::Anchor;
        using fo4::hud::Edge;

        using namespace draw;
        namespace bars = styles::bars;

        constexpr ImU32 kBlack = IM_COL32(0, 0, 0, 255);

        bool Minimal() { return fo4::hud::layout::CurrentFamily() == core::hudlayout::Family::Fo76Minimal; }

        // Condition and survival rows share one bar: 128 x 11, fill inset 2, icon centre 23 from the bar, rows 37 apart.
        constexpr Inset kBar{.side = 2, .top = 2, .bottom = 2, .rim = false};

        // The needs readouts (Right::readouts): icon and number pairs in a row from x, centred on cy. A step puts
        // each pair in a column that wide. Returns the row's width; draw = false only measures it.
        float Readouts(const Right& right, float x, float cy, float cap, ImU32 ink, float alpha, bool draw = true, float step = 0) {
            fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Readouts);
            const float icon = cap * 1.8F, x0 = x;
            for (std::size_t i = 0; i < right.readouts.size(); ++i) {
                const auto& row = right.readouts[i];
                if (step > 0) x = x0 + step * static_cast<float>(i);
                else if (i > 0) x += cap;
                if (draw) Icon(row.icon, x + icon / 2, cy, icon, ink, alpha, kDrop);
                x += icon + cap * 0.35F;
                if (draw) Caps(x, cy - cap / 2, cap, row.text, Fade(ink, alpha), false, Align::Left, 0.0F, kDrop);
                x += CapsWidth(cap, row.text);
            }
            return x - x0;
        }

        void NeedIcon(const char* icon, float cx, float cy, float size, float value, const Palette& palette, float alpha) {
            const auto look = core::hud::styles::NeedIcon(value);
            if (!look.shown) return;
            const ImU32 ink = look.low ? WarningInk(palette) : palette.hud;
            const float a = alpha;
            Icon(icon, cx, cy, size, ink, a * 0.3F, kDrop);
            auto* list = fo4::Canvas();
            const float top = cy + size / 2 - size * look.fill;
            list->PushClipRect(fo4::Stage(cx - size + GroupShift().x, top + GroupShift().y), fo4::Stage(cx + size + GroupShift().x, cy + size + GroupShift().y), true);
            Icon(icon, cx, cy, size, ink, a);
            list->PopClipRect();
        }

        // The vehicle bar's icon (fusionui::screens::hud::VehicleIcon) under the HUD's drop shadow.
        void VehicleMark(float cx, float cy, float size, ImU32 color, float alpha) {
            Filtered(kDrop, Fade(color, alpha), [&](float dx, float dy, ImU32 c) {
                fusionui::screens::hud::VehicleIcon(fo4::Canvas(), [&](float x, float y) { return fo4::Stage(x + dx + GroupShift().x, y + dy + GroupShift().y); },
                                                    cx, cy, size, c);
            });
        }

        void Star(float cx, float cy, float r, ImU32 color) {
            ImVec2 points[10];
            for (int i = 0; i < 10; ++i) {
                const float angle = -1.5707963F + 3.14159265F * static_cast<float>(i) / 5.0F;
                const float radius = i % 2 == 0 ? r : r * 0.42F;
                points[i] = fo4::Stage(cx + radius * std::cos(angle) + GroupShift().x, cy + radius * std::sin(angle) + GroupShift().y);
            }
            fo4::Canvas()->AddConcavePolyFilled(points, 10, color);
        }

        // An ammo or grenade name ending at x, shrunk to stay beside its counter rather than reach across the screen.
        void NameCaps(float x, float capTop, std::string_view name, ImU32 ink) {
            if (name.empty()) return;
            constexpr float kCap = 16, kFit = 300;
            const float cap = std::min(kCap, kCap * kFit / CapsWidth(kCap, name));
            Caps(x, capTop + (kCap - cap) / 2, cap, name, ink, false, Align::Right, 0.0F, kDrop);
        }
    }

    void HealthGroup(const Health& health, const Palette& colors, float alpha, const Fades& fades) {
        const auto palette = HealthPalette(colors, health);

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Health);
        Anchor(Edge::Left);
        const float radsAlpha = alpha * fades.rads;
        // The group's alpha, not the HP bar's: that fades out while health is full.
        if (health.vehicle >= 0) {
            VehicleMark(90, 1025, 20, colors.hud, alpha);
            Meter(115, 1020, 429, 1030, health.vehicle, colors.hud, alpha);
        }
        alpha *= fades.hp;
        const auto hud = Fade(palette.hud, alpha);
        Caps(73, 996, 17, fusionhud::i18n::Text("$FusionHUD_HP", "HP"), hud, true, Align::Left, 0.0F, kDrop);
        constexpr float kInner0 = 118, kInner1 = 426, kTop = 1002, kBottom = 1010, kWidth = kInner1 - kInner0;
        const float rads = std::clamp(health.rads, 0.0F, 1.0F);
        const float hp = std::clamp(health.hp, 0.0F, 1.0F - rads);
        const float glow = std::clamp(health.glow, 0.0F, hp);
        if (glow > 0) {
            Box(114, 998, 430, 1014, Fade(IM_COL32(142, 229, 57, 255), alpha));
            Box(116, 1000, 428, 1012, Fade(IM_COL32(29, 61, 41, 255), alpha));
        } else {
            Panel(115, 999, 429, 1013, Fade(kTrack, alpha), Fade(kBlack, alpha));
        }
        const auto fill = HealthFillInk(colors, health);
        // HUD colour at 95% (243,209,115 on the default cream).
        if (hp > 0) Fill(kInner0, kTop, kInner0 + kWidth * hp, kBottom, Mix(fill, kBlack, 0.05F), alpha * health.flashOpacity.value_or(1));
        if (const float healed = health.Healed(); healed > hp) Fill(kInner0 + kWidth * hp, kTop, kInner0 + kWidth * healed, kBottom, fill, alpha * 0.45F);
        if (rads > 0) Fill(kInner1 - kWidth * rads, kTop, kInner1, kBottom, RadsInk(palette), alpha * health.radsFlashOpacity.value_or(1));
        if (glow > 0) {
            const float x1 = kInner0 + kWidth * glow;
            Box(x1 + 1, kTop, kInner1, kBottom, Fade(IM_COL32(142, 229, 57, 255), alpha * 0.25F));
            Box(kInner0, kTop, x1, kBottom, Fade(IM_COL32(29, 61, 41, 255), alpha * 0.6F));
            auto* list = fo4::Canvas();
            list->PushClipRect(fo4::Stage(kInner0, kTop), fo4::Stage(x1 + 1, kBottom + 1), true);
            for (float x = kInner0 - 51; x < x1; x += 42)
                list->AddQuadFilled(fo4::Stage(x, kTop), fo4::Stage(x + 21, kTop), fo4::Stage(x + 51, kBottom + 1), fo4::Stage(x + 30, kBottom + 1),
                                    Fade(IM_COL32(173, 223, 77, 255), alpha));
            list->PopClipRect();
        }
        for (int i = 1; health.segments && i < 5; ++i) {
            const float x = std::round(kInner0 + kWidth * static_cast<float>(i) / 5);
            Box(x - 1, 999, x, 1013, Fade(IM_COL32(24, 28, 29, 140), alpha));
        }
        Caps(447, 998, 18, health.value, hud, false, Align::Left, 0.0F, kDrop);
        float dot = 447 + CapsWidth(18, health.value) + 14;
        for (const auto& key : health.dots) {
            Icon(key, dot + 10, 1006, 20, palette.hud, alpha, kDrop);
            dot += 24;
        }
        fusionui::fo4::hud::Part radiation(fusionui::fo4::hud::LayoutId::Radiation);
        Anchor(Edge::Left);
        if (health.radsGained > 0)
            Caps(429, 972, 16, std::vformat(fusionhud::i18n::Text("$FusionHUD_RadsGained", "+{} RADS"), std::make_format_args(health.radsGained)), Fade(RadsInk(palette), radsAlpha), false, Align::Right, 1.3F, kDrop);
        if (health.radiation) {
            alpha = radsAlpha;
            auto* list = fo4::Canvas();
            const auto center = fo4::Stage(464.5F, 972.5F);
            for (int ring = 12; ring >= 1; --ring) {
                const float t = static_cast<float>(ring) / 12.0F;
                list->AddCircle(center, fo4::Px(20.5F + static_cast<float>(ring)), Fade(uicolors::Color(uicolors::Role::Rads, IM_COL32(255, 75, 50, 255)), alpha * (0.30F - 0.28F * t)), 0,
                                fo4::Px(1.0F));
            }
            list->AddCircleFilled(center, fo4::Px(20.5F), Fade(RadsInk(palette), alpha), 48);
            list->AddCircle(center, fo4::Px(20.0F), Fade(IM_COL32(0, 0, 0, 255), alpha), 48, fo4::Px(1.5F));
            // The rads icon: blades 60 degrees wide from 0.21 to 0.9 of the radius round a 0.13 hub.
            const auto ink = Fade(IM_COL32(0, 0, 0, 150), alpha);
            const float outer = fo4::Px(18.5F), inner = fo4::Px(3.9F);
            // One path per blade: wedges filled side by side double their anti-aliased seams at this alpha.
            for (const float middle : {90.0F, 210.0F, 330.0F}) {
                const float a0 = (middle - 30) * std::numbers::pi_v<float> / 180, a1 = (middle + 30) * std::numbers::pi_v<float> / 180;
                list->PathArcTo(center, outer, a0, a1, 12);
                list->PathArcTo(center, inner, a1, a0, 4);
                list->PathFillConcave(ink);
            }
            list->AddCircleFilled(center, fo4::Px(2.4F), ink, 16);
        }
    }

    void RightGroup(const Right& right, const Palette& palette, float base, const Fades& fades) {
        const fusionui::styles::ConditionPresentation display(right, true, false);

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Weapon);
        Anchor(Edge::Right);
        float alpha = base * fades.overheat;
        auto hud = Fade(palette.hud, alpha);
        const bool minimal = Minimal();
        Shifted upper(0, minimal ? 52.0F : 0.0F);
        if (right.overheat >= 0) {
            Meter(1490, 817, 1804, 832, right.overheat, palette.hud, alpha, false, {.top = 4});
            Icon("hud.overheat", 1827, 821, 30, palette.hud, alpha, kDrop);
        }
        alpha = base * fades.explosives;
        hud = Fade(palette.hud, alpha);
        if (right.explosives >= 0) {
            fusionui::fo4::hud::Part grenades(fusionui::fo4::hud::LayoutId::Grenades);
            if (right.explosiveRuns.empty()) Icon(right.explosiveIcon, 1768, 865, 32, palette.hud, alpha, kDrop);
            else Runs(right.explosiveRuns, right.explosiveRunsGrid, 1768, 865, 32, palette.hud, alpha, kDrop);
            Caps(1838, 853, 24, std::to_string(right.explosives), hud, true, Align::Right, 0.0F, kDrop);
            NameCaps(1740, 859, right.explosiveName, hud);
        }
        if (right.ammo) {
            // Two guns: at full size the line reaches over the condition row below.
            const auto line = screens::hud::AmmoLine(right, 3, " / ", " | ");
            const float cap = line.size() > 16 ? 21.0F : 26.0F;
            Caps(1838, 898, cap, line, Fade(palette.hud, base * fades.ammo), true, Align::Right, 0.0F, kDrop);
            float nameEnd = 1838 - CapsWidth(cap, line, true) - 14;
            if (!right.equippedArt.empty()) {
                fusionhud::weaponlayout::Part picture(fusionhud::weaponlayout::Slot::Picture);
                const float x1 = nameEnd;
                nameEnd = screens::hud::ArtEndingAt(right.equippedArt, x1 - 170, 884, x1, 915);
                ConditionArt(right.equippedArt, 1, nameEnd, 884, x1, 915, palette.hud, base * fades.ammo, kDrop);
                nameEnd -= 14;
            }
            // Level with the counts' cap top, or centred on the picture: pushed left by it, the name stands over the condition
            // row's icon and needs the room.
            NameCaps(nameEnd, right.equippedArt.empty() ? 898.0F : 891.5F, right.ammoName, Fade(palette.hud, base * fades.ammo));
        }
        alpha = base * fades.condition;
        hud = Fade(palette.hud, alpha);
        const float rowY = minimal ? 70.0F : 0.0F;
        if (right.condition >= 0) {
            fusionhud::weaponlayout::Part conditionPart(fusionhud::weaponlayout::Slot::Condition);
            Shifted moved(0, rowY);
            const float iconX = display.swap ? 1641.0F : 1467.0F;
            const float captionX = display.swap ? (display.icon ? 1665.0F : 1626.0F) : (display.icon ? 1443.0F : 1482.0F);
            if (display.text)
                Caps(captionX, 919, 17, fusionhud::i18n::Text("$ItemInfo_CND", "CND"), hud, true, display.swap ? Align::Left : Align::Right, 0, kDrop);
            if (!display.percent.empty())
                Caps(display.swap ? 1482.0F : 1626.0F, 919, 18, display.percent, hud, false, display.swap ? Align::Right : Align::Left, 0, kDrop);
            if (display.icon && !right.weaponRuns.empty()) Runs(right.weaponRuns, right.weaponRunsGrid, iconX, 932, 34, palette.hud, alpha, kDrop);
            else if (display.icon) Icon(right.weaponIcon, iconX, 932, 26, palette.hud, alpha, kDrop);
            for (const auto& span : screens::hud::ConditionSpans(right, 1490, 1618, 8)) {
                const auto condition = ConditionMeter(span.condition);
                if (span.art) {
                    ConditionArt(*span.art, span.condition, span.x0, 915, span.x1 + 1, 950, palette.hud, alpha, kDrop);
                    continue;
                }
                const bars::Mirror mirror(bars::WeaponReversed(true));
                if (span.threshold > 0 && span.condition <= 1) {
                    Meter(span.x0, 926, span.x1, 937, 0, palette.hud, alpha, true, kBar);
                    const auto shift = GroupShift();
                    fusionui::styles::RightCondition(fo4::Canvas(), fo4::Stage(span.x0 + 2 + shift.x, 928 + shift.y),
                        fo4::Stage(span.x1 - 2 + shift.x, 935 + shift.y), span.condition, span.threshold, Fade(palette.hud, alpha));
                    continue;
                }
                Meter(span.x0, 926, span.x1, 937, condition.fill, palette.hud, alpha, true, kBar);
                if (condition.overRepaired) {
                    const float mid = (span.x0 + span.x1) / 2;
                    const ImU32 strip = Mix(palette.hud, IM_COL32(0, 0, 0, 255), 0.51F);
                    Box(mid, 930, span.x1 - 3, 933, Fade(strip, alpha * 0.5F));
                    Box(mid + 1, 931, span.x1 - 4, 932, Fade(strip, alpha));
                }
            }
        }
        fusionui::fo4::hud::Part needsPart(fusionui::fo4::hud::LayoutId::Needs);
        Anchor(Edge::Right);
        alpha = base * fades.needs;
        hud = Fade(palette.hud, alpha);
        auto sleepPalette = palette;
        sleepPalette.hud = StrainInk(fusionui::screens::hud::SleepStrain(right.sleep), palette);
        const auto strained = [&](float value) {
            auto inked = palette;
            inked.hud = StrainInk(fusionui::screens::hud::NeedStrain(value), palette);
            return inked;
        };
        const auto need = [&](float x0, float x1, float iconX, float value, const char* icon) {
            if (value < 0) return;
            const auto ink = strained(value).hud;
            {
                const bars::Mirror mirror;
                Meter(x0, 963, x1, 974, value, ink, alpha, false, kBar);
            }
            Icon(icon, iconX, 968.5F, 26, ink, alpha, kDrop);
        };
        if (minimal) {
            Shifted moved(0, rowY);
            NeedIcon("hud.hunger", 1782, 932, 28, right.hunger, strained(right.hunger), alpha);
            NeedIcon("hud.thirst", 1820, 932, 28, right.thirst, strained(right.thirst), alpha);
            NeedIcon("hud.feral", 1744, 932, 28, right.feral, palette, alpha);
            NeedIcon("effect.sleep", right.feral >= 0 ? 1706 : 1744, 932, 28, fusionui::screens::hud::SleepFill(right.sleep), sleepPalette, alpha);
            NeedIcon("hud.hygiene", right.feral >= 0 ? 1668.0F : 1706.0F, 932, 28, right.hygiene, palette, alpha);
        } else {
            need(1490, 1618, 1641, right.hunger, "hud.hunger");
            need(1679, 1807, 1830, right.thirst, "hud.thirst");
            if (right.feral >= 0) {
                {
                    const bars::Mirror mirror;
                    Meter(1490, 963, 1807, 974, right.feral, palette.hud, alpha, false, kBar);
                }
                Icon("hud.feral", 1830, 968.5F, 26, palette.hud, alpha, kDrop);
            }
            if (right.sleep >= 0) {
                {
                    const bars::Mirror mirror;
                    Meter(1301, 963, 1429, 974, fusionui::screens::hud::SleepFill(right.sleep), sleepPalette.hud, alpha, false, kBar);
                }
                Icon("effect.sleep", 1452, 968.5F, 26, sleepPalette.hud, alpha, kDrop);
            }
        }
        alpha = base * fades.ap;
        hud = Fade(ApInk(palette), alpha);
        {
            fusionui::fo4::hud::Part ap(fusionui::fo4::hud::LayoutId::Ap);
            const float trail = right.apCosts.empty() ? -1.0F : right.ap;
            const auto label = fusionhud::i18n::Text("$FusionHUD_AP", "AP");
            // The end of the meter that fatigue took, as rads on HP.
            const auto fatigue = [&](float x0, float y0, float x1, float y1) {
                const Inset inset;
                const float inner1 = x1 - inset.side, taken = (inner1 - x0 - inset.side) * std::clamp(right.fatigue, 0.0F, 1.0F);
                if (taken > 0) Fill(inner1 - taken, y0 + inset.top, inner1, y1 - inset.bottom, RadsInk(palette), alpha);
            };
            if (minimal) {
                Anchor(Edge::Left);
                Caps(73, 1025, 17, label, hud, true, Align::Left, 0.0F, kDrop);
                const bars::Mirror mirror;
                Meter(115, 1028, 429, 1042, ApAfterQueue(right), Fade(ApInk(palette), right.flashOpacity.value_or(1)), alpha, false, {}, trail);
                fatigue(115, 1028, 429, 1042);
            } else {
                {
                    const bars::Mirror mirror;
                    Meter(1490, 999, 1804, 1013, ApAfterQueue(right), Fade(ApInk(palette), right.flashOpacity.value_or(1)), alpha, false, {}, trail);
                    fatigue(1490, 999, 1804, 1013);
                }
                Caps(1816, 997, 17, label, hud, true, Align::Left, 0.0F, kDrop);
            }
        }
        fusionui::fo4::hud::Part effectsPart(fusionui::fo4::hud::LayoutId::Effects);
        Anchor(Edge::Right);
        alpha = base * fades.effects;
        constexpr float kCard = 29, kPitch = 39, kTop = 1029;
        float x = 1827 - kCard;
        for (auto it = right.effects.rbegin(); it != right.effects.rend(); ++it) {
            const ImU32 plate = it->negative ? WarningInk(palette) : palette.hud;
            Box(x - 3, kTop - 3, x + kCard + 2, kTop + kCard + 2, Fade(IM_COL32(0, 0, 0, 64), alpha));
            Box(x, kTop, x + kCard - 1, kTop + kCard - 1, Fade(plate, alpha));
            if (it->negative) Box(x, kTop + kCard / 2, x + kCard - 1, kTop + kCard - 1, Fade(IM_COL32(0, 0, 0, 110), alpha));
            if (it->remaining >= 0 && it->remaining < 1)
                Box(x, kTop, x + kCard - 1, kTop + (kCard - 1) * (1.0F - it->remaining), Fade(IM_COL32(0, 0, 0, 110), alpha));
            const auto fifth = [&](int shift) { return (((plate >> shift) & 0xFF) / 5) << shift; };
            // The glyph fills ~63% of its box, with no shadow.
            Icon(it->icon, x + kCard / 2, kTop + kCard / 2, kCard * 0.63F, fifth(IM_COL32_R_SHIFT) | fifth(IM_COL32_G_SHIFT) | fifth(IM_COL32_B_SHIFT) | IM_COL32_A_MASK, alpha);
            if (it->count > 1) {
                Panel(x + kCard - 10, kTop + kCard - 12, x + kCard + 8, kTop + kCard + 10, Fade(palette.hud, alpha), Fade(IM_COL32(0, 0, 0, 128), alpha));
                Caps(x + kCard - 1, kTop + kCard - 8, 14, std::to_string(it->count), Fade(kInk, alpha), true, Align::Center);
            }
            x -= kPitch;
        }
    }

    // Hygiene over the HP bar, its icon outside it as HP's caption is: the right side's rows hold the weapon, overheat,
    // grenades, the fusion core and the radio. Between the team list above and the location name over the bar. The
    // readouts go under the bar, below the vehicle and magicka bars when they show; Minimal's needs row shares a line
    // with the condition meter, so it keeps only the readouts here, on the HP row past the value and its damage icons.
    void ModNeedsRow(const Frame& frame, const Palette& palette, float alpha) {
        const auto& right = frame.right;
        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Health);
        Anchor(Edge::Left);
        if (Minimal()) {
            // Its own piece, outside the HP group's shrink: stage units beside the small HP row.
            Readouts(right, 400, 1016, 11, palette.hud, alpha);
            return;
        }
        if (right.hygiene >= 0) {
            {
                const bars::Mirror mirror;
                Meter(115, 905, 243, 916, right.hygiene, palette.hud, alpha, false, kBar);
            }
            Icon("hud.hygiene", 92, 910.5F, 26, palette.hud, alpha, kDrop);
        }
        const float below = (frame.health.vehicle >= 0 ? 1045.0F : 1031.0F) + (frame.magicka ? 29.0F : 0.0F);
        // Thirds of the bar, from HP's label.
        Readouts(right, 79, below, 14, palette.hud, alpha, true, (429.0F - 79.0F) / 3);
    }

    void CompassGroup(const Compass& compass, const Palette& palette, float alpha, bool insideArea, bool powerArmor, float areaAge) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Compass);
        Anchor(Edge::Center);
        constexpr float kLeft = 708, kRight = 1210, kLine = 1010, kSpan = 2 * fusionui::screens::hud::kCompassHalfView;  // degrees across the band
        auto* list = fo4::Canvas();
        const auto hud = Fade(palette.hud, alpha);
        const auto foot = [&](float position) -> ImVec2 {
            if (compass.dial) return fusionhud::helmetdial::Foot(*compass.dial, position, fo4::Stage, {960, 540});
            return {(kLeft + kRight) / 2 + std::clamp(position, -1.0F, 1.0F) * (kRight - kLeft) / 2, kLine};
        };
        if (!powerArmor)
            list->AddRectFilledMultiColor(fo4::Stage(kLeft + 3, 962), fo4::Stage(kRight - 2, kLine), IM_COL32(24, 28, 29, 0), IM_COL32(24, 28, 29, 0),
                                          Fade(IM_COL32(24, 28, 29, 165), alpha), Fade(IM_COL32(24, 28, 29, 165), alpha));
        if (const auto roll = core::hud::AreaRollPose(insideArea, areaAge); roll.sweep > 0 || roll.text > 0) {
            // The gold (#f5cb5b, 75%) flash rises once on entry.
            const ImU32 glow = powerArmor ? Fade(palette.hud, alpha * 0.67F) : Fade(Tint(palette.header, palette), alpha * 0.55F);
            const float top = powerArmor ? 965.0F : 975.0F, bottom = powerArmor ? 1014.0F : kLine;
            const float half = ((kRight - 2) - (kLeft + 3)) / 2 * roll.sweep, x0 = 960 - half, x1 = 960 + half;
            if (compass.dial) {
                constexpr int kPieces = 20;
                for (int i = 0; i < kPieces; ++i) {
                    const auto a = foot((static_cast<float>(i) * 2 / kPieces - 1) * roll.sweep), b = foot((static_cast<float>(i + 1) * 2 / kPieces - 1) * roll.sweep);
                    for (const ImU32 ink : {glow, Fade(Tint(IM_COL32(245, 203, 91, 191), palette), alpha * roll.flash)}) {
                        if (!(ink >> IM_COL32_A_SHIFT) || b.x <= a.x) continue;
                        list->AddRectFilledMultiColor(fo4::Stage(a.x, a.y - 45), fo4::Stage(b.x, a.y), IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0), ink, ink);
                        // Its right edge on the next piece's left.
                        const int last = list->VtxBuffer.Size;
                        list->VtxBuffer[last - 3].pos.y = fo4::Stage(b.x, b.y - 45).y;
                        list->VtxBuffer[last - 2].pos.y = fo4::Stage(b.x, b.y).y;
                    }
                }
            } else if (half > 0) {
                list->AddRectFilledMultiColor(fo4::Stage(x0, top), fo4::Stage(x1, bottom), IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0), glow, glow);
                if (powerArmor) list->AddRectFilled(fo4::Stage(x0, bottom), fo4::Stage(x1, 1050), glow);
                if (roll.flash > 0) {
                    const ImU32 gold = Fade(Tint(IM_COL32(245, 203, 91, 191), palette), alpha * roll.flash);
                    list->AddRectFilledMultiColor(fo4::Stage(x0, top), fo4::Stage(x1, bottom), IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0), gold, gold);
                }
            }
            const auto middle = foot(0);
            Caps(middle.x, compass.dial ? middle.y + 26 : middle.y - 41, 10.5F, fusionhud::i18n::Text("$FusionHUD_InsideObjectiveArea", "INSIDE OBJECTIVE AREA"), Fade(palette.hud, alpha * roll.text), true, Align::Center, 0.6F, kDrop);
            if (!compass.dial) list->AddCircle(fo4::Stage(956, kLine + 1), fo4::Px(9.5F), Fade(palette.hud, alpha * roll.text), 0, fo4::Px(3.0F));
        }
        static constexpr const char* kLetters[] = {"N", "E", "S", "W"};
        for (int i = 0; i < 4 && !compass.dial; ++i) {
            float delta = std::fmod(static_cast<float>(i) * 90.0F - compass.heading + 540.0F, 360.0F) - 180.0F;
            if (std::abs(delta) > kSpan / 2 - 4) continue;
            const float x = std::round((kLeft + kRight) / 2 + delta / kSpan * (kRight - kLeft));
            Box(x - 1, kLine + 1, x, kLine + 9, hud);
            Caps(x, 1024, 17, kLetters[i], hud, true, Align::Center, 0.0F, kDrop);
        }
        auto inks = MarkerInks(palette);
        if (compass.dial) inks = {palette.hud, IM_COL32(186, 138, 44, 255), palette.hud, markers::kDark};
        for (const auto& marker : compass.markers) {
            const auto [x, line] = foot(marker.position);
            const float dotX = compass.dial ? x : x + 2;
            const auto tint = CompassInk(marker, palette);
            if (marker.isLocation) {
                Icon(marker.icon, x, line - 3 - 15 * marker.scale, 30 * marker.scale, tint, alpha * marker.alpha * UndiscoveredAlpha(marker), kDrop);
                continue;
            }
            const auto stage = [](float px, float py) { return fo4::Stage(px, py); };
            if (marker.icon == "compass.enemy" && marker.pet) {
                Marker(markers::Shape::Paw, dotX, line - 20, 1.8F, {tint, marker.color ? marker.color : inks.gold, tint, markers::kDark}, alpha);
                fusionui::screens::hud::HeightArrow(list, stage, dotX, line - 28, line - 12, marker.height, 4, Fade(tint, alpha));
                continue;
            }
            if (marker.icon == "compass.enemy") {
                list->AddCircleFilled(fo4::Stage(dotX, line - 20), fo4::Px(6), Fade(tint, alpha));
                fusionui::screens::hud::HeightArrow(list, stage, dotX, line - 26, line - 14, marker.height, 4, Fade(tint, alpha));
                continue;
            }
            if (marker.frame == "Corpse") {
                constexpr auto style = fusionhud::hudrules::CompassStyle::kFo76;
                Icon(marker.icon, dotX, line - 20, fusionhud::hudrules::CompassSizes(style).icon * fusionhud::hudrules::CorpseMarkerScale(style), tint, alpha, kDrop);
                fusionui::screens::hud::HeightArrow(list, stage, dotX, line - 26, line - 14, marker.height, 4, Fade(tint, alpha));
                continue;
            }
            if (marker.icon.starts_with("compass.quest")) {
                const auto shape = markers::Pin(marker.mainQuest || marker.icon == "compass.quest.main", marker.icon == "compass.quest.door");
                const auto box = markers::Bounds(shape);
                const float scale = 48.0F / (box.bottom - box.top);
                Marker(shape, x, line + 1.5F - box.bottom * scale, scale, inks, alpha);
            } else {
                Icon(marker.icon, x, line - 22.5F, 50, tint, alpha, kDrop);
            }
            fusionui::screens::hud::HeightArrow(list, stage, marker.height > 0 ? x : x + 17, line - 44, line - 36, marker.height, 4, Fade(tint, alpha));
        }
        // The bar draws over the markers.
        if (!powerArmor) {
            Box(kLeft, kLine, kRight, kLine + 2, hud);
            Box(kLeft, 1002, kLeft + 2, kLine + 2, hud);
            Box(kRight - 2, 1002, kRight, kLine + 2, hud);
        }
        const auto x = [&](const CompassMarker& marker) { return foot(marker.position).x; };
        const auto width = [](const CompassMarker& marker, const std::string& text) {
            return CapsWidth(17, Upper(text)) + CompassArrowWidth(marker, 17) + marker.titleStars * 20.0F;
        };
        CompassTexts(compass.markers, x, width, [&](const CompassMarker& marker, const std::string& text, int row) {
            const auto tint = CompassInk(marker, palette);
            const float fade = alpha * (marker.isLocation ? marker.alpha * UndiscoveredAlpha(marker) : 1.0F);
            const float top = foot(marker.position).y - 73 - static_cast<float>(row) * 24, left = x(marker) - width(marker, text) / 2;
            Caps(left, top, 17, Upper(text), Fade(tint, fade), false, Align::Left, 0.0F, kDrop);
            const float after = left + CapsWidth(17, Upper(text));
            fusionui::screens::hud::CompassArrow(list, [](float px, float py) { return fo4::Stage(px, py); }, after + 2, top + 8.5F, 17, marker.arrow, compass.chevrons,
                         Fade(tint, fade));
            for (int i = 0; i < marker.titleStars; ++i)
                Icon("legendary.star", after + CompassArrowWidth(marker, 17) + 11 + static_cast<float>(i) * 20, top + 8.5F, 17, tint, fade, kDrop);
        });
    }

    void QuestTracker(const std::vector<Quest>& quests, const Palette& palette, float alpha) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Quests);
        Anchor(Edge::Right);
        constexpr float kRight = 1847, kIconX = 1868.5F, kObjectiveCap = 16.4F, kFit = 585;
        // Cap tops: each objective 28 below the title; the next title 42 below the last objective, 64 past an event divider.
        float title = fusionui::styles::hudDraw::BelowClock(true, 72);
        for (std::size_t i = 0; i < quests.size() && i < 4; ++i) {
            const auto& quest = quests[i];
            // The Fallout 76 scheme draws its own inks: a #F5CB5B title over full-strength cream objectives; the gold
            // header, tinted, reads darker than them.
            const bool fo76Inks = theme::Fo76Inks();
            const auto tracker = core::hud::styles::QuestTrackerInk(palette.hud, alpha);
            const auto gold = fo76Inks ? Fade(theme::Gold, alpha) : tracker.title;
            Caps(kRight - 1, title - 2, 18, Upper(quest.title), gold, true, Align::Right, 0.35F, kDrop);
            if (!quest.event) {
                auto look = MarkerInks(palette);
                look.gold = gold | IM_COL32_A_MASK;
                const auto shape = fusionhud::core::fo76markers::Tracker(quest.main);
                Marker(shape, kIconX, title + 7, shape == markers::Shape::QuestSquare ? 0.85F : 1.0F, look, alpha);
            } else {
                Icon("item.quest", kIconX, title + 7, 20, palette.hud, alpha, kDrop);
            }
            const auto objectiveInk = fo76Inks ? Fade(palette.hud, alpha) : tracker.objective;
            const auto warning = Fade(WarningInk(palette), alpha);
            // Without a title the first objective takes its line.
            float last = quest.title.empty() ? title - 28 : title;
            if (quest.timer >= 0) {
                last += 26;
                Caps(kRight, last - 2, 14, fusionhud::hudrules::TimeRemaining(quest.timer),
                     fusionhud::questtracker::TimerCritical(quest.timer) ? warning : objectiveInk, false, Align::Right, 0.3F, kDrop);
            }
            for (const auto& objective : quest.objectives) {
                last += 28;
                const auto text = fusionhud::hudrules::ObjectiveLine(objective);
                const float width = CapsWidth(kObjectiveCap, text, false, 0.3F);
                const float cap = width > kFit ? kObjectiveCap * kFit / width : kObjectiveCap;
                const auto ink = objective.state == ObjectiveState::Failed ? warning : objective.state == ObjectiveState::Completed ? Fade(objectiveInk, 0.55F) : objectiveInk;
                Caps(kRight, last - 2 + (kObjectiveCap - cap) / 2, cap, text, ink, false, Align::Right, 0.3F, kDrop);
                if (!objective.alert.empty())
                    Caps(kRight - std::min(width, kFit) - 14, last - 2, 14, objective.alert, Fade(warning, fusionhud::hudrules::AlertPulse(ImGui::GetTime())),
                         true, Align::Right, 0.3F, kDrop);
                if (objective.progress < 0) continue;
                constexpr float kMeterWidth = 220;
                if (!objective.left.empty() || !objective.right.empty()) {
                    last += 18;
                    Caps(kRight - kMeterWidth, last, 11, objective.left, objectiveInk, false, Align::Left, 0.3F, kDrop);
                    Caps(kRight, last, 11, objective.right, objectiveInk, false, Align::Right, 0.3F, kDrop);
                }
                last += 18;
                const auto [from, to] = fusionhud::questtracker::MeterSpan(objective.progress, objective.twoWay);
                Meter(kRight - kMeterWidth, last, kRight, last + 7, 0, palette.hud, alpha, false, {.side = 2, .top = 2, .bottom = 2});
                const float inner = kMeterWidth - 4;
                if (to > from) Fill(kRight - kMeterWidth + 2 + inner * from, last + 2, kRight - kMeterWidth + 2 + inner * to, last + 5, palette.hud, alpha);
                if (objective.twoWay) Box(kRight - kMeterWidth / 2, last - 2, kRight - kMeterWidth / 2, last + 9, Fade(palette.hud, alpha));
                last -= 9;
            }
            const bool divider = quest.event && i + 1 < quests.size() && !quests[i + 1].event;
            if (divider) {
                auto* list = fo4::Canvas();
                const auto at = [&](float a) { return Fade(Tint(palette.header, palette), alpha * a); };
                list->AddRectFilledMultiColor(fo4::Stage(1530, last + 49), fo4::Stage(1640, last + 51), at(0), at(0.72F), at(0.72F), at(0));
                list->AddRectFilledMultiColor(fo4::Stage(1640, last + 49), fo4::Stage(kRight + 1, last + 51), at(0.72F), at(1), at(1), at(0.72F));
            }
            title = last + (divider ? 64 : 42);
        }
    }

    // The vehicle's row under the meter; the stealth brackets and the details under it step down for it.
    static float VehicleStep(const Enemy& enemy) { return enemy.vehicle >= 0 ? 16.0F : 0.0F; }

    void EnemyGroup(const Enemy& enemy, const Palette& palette, float alpha, bool stealth) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Enemy);
        Anchor(Edge::Center);
        const ImU32 color = enemy.color ? enemy.color : enemy.hostile ? EnemyInk(palette) : palette.hud;
        const auto tint = Fade(color, alpha);
        if (enemy.legendary) Icon("hud.enemy.legendary", 830, 44.5F, 26, color, alpha, kDrop);
        if (enemy.level >= 0) {
            Box(815, 60, 845, 84, tint);
            Caps(830, 65, 14, std::to_string(enemy.level), Fade(kInk, alpha), true, Align::Center);
        }
        const auto name = Upper(enemy.name);
        Caps(857, 62, 13, name, tint, true, Align::Left, 0.4F, kDrop);
        float x = 857 + CapsWidth(13, name, true, 0.4F) + 14;
        for (int i = 0; i < enemy.stars; ++i, x += 22) Icon("legendary.star", x + 8, 71, 18, color, alpha, kDrop);
        if (enemy.skull) { Icon(enemy.skullIcon, x + 10, 71, 24, color, alpha, kDrop); x += 28; }
        if (enemy.boss) Icon("hud.team.leader", x + 10, 71, 24, color, alpha, kDrop);
        Meter(804, 92, 1118, 107, enemy.preview >= 0 ? enemy.preview : enemy.health, color, alpha, false, {}, enemy.trail);
        if (enemy.preview >= 0) {
            constexpr Inset inset{};
            const float x0 = 804 + inset.side, width = 1118 - inset.side - x0;
            Fill(x0 + width * enemy.preview, 92 + inset.top, x0 + width * enemy.health, 107 - inset.bottom, color,
                 alpha * fusionui::screens::hud::DamagePreviewBlink(ImGui::GetTime()), false);
        }
        for (std::size_t i = 0; i < enemy.dots.size(); ++i) Icon(enemy.dots[i], 1138 + static_cast<float>(i) * 24, 99.5F, 20, color, alpha, kDrop);
        if (enemy.vehicle >= 0) {
            VehicleMark(791, 116, 17, color, alpha);
            Meter(804, 111, 1118, 121, enemy.vehicle, color, alpha);
        }
        const float details = (stealth ? 143.0F : 107.0F) + VehicleStep(enemy);
        if (!enemy.healthText.empty()) DetailsRow(961, details, 1.0F, enemy.healthText, enemy.resistances, color, alpha);
        if (!enemy.weapon.empty()) Caps(961, details + 44, 15, Upper(enemy.weapon), tint, false, Align::Center, 0.0F, kDrop);
    }

    void StealthBrackets(const Stealth& stealth, const Palette& palette, float alpha, float drop) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Stealth);
        Anchor(Edge::Center);
        const auto ink = Fade(StealthInk(stealth, palette), alpha);
        const auto text = Upper(stealth.text);
        // A longer translation pushes the brackets out, so they never close over it.
        const float half = std::max(75.0F, CapsWidth(14, text) / 2 + 8) + std::clamp(stealth.spread, 0.0F, 1.0F) * 70;
        Filtered(kDrop, ink, [&](float dx, float dy, ImU32 c) {
            dy += drop;
            const float left = 959.5F - half - 10 + dx, right = 959.5F + half + 10 + dx;
            Box(left, 113 + dy, left + 1, 143 + dy, c); Box(left + 2, 113 + dy, left + 10, 114 + dy, c); Box(left + 2, 142 + dy, left + 10, 143 + dy, c);
            Box(right - 1, 113 + dy, right, 143 + dy, c); Box(right - 10, 113 + dy, right - 2, 114 + dy, c); Box(right - 10, 142 + dy, right - 2, 143 + dy, c);
        });
        Caps(959.5F, 121 + drop, 14, text, ink, false, Align::Center, 0.0F, kDrop);
    }

    void CritMeter(const Crit& crit, const Palette& palette, float alpha) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Crit);
        Anchor(Edge::Center);
        Caps(818, 775, 15, fusionhud::i18n::Text("$CRIT", "CRIT"), Fade(Tint(palette.header, palette), alpha), true, Align::Right, 0.0F, kDrop);
        Meter(832, 776, 1148, 790, crit.fill, Fade(palette.hud, crit.flashOpacity.value_or(1)), alpha, false, {.side = 4, .frame = 0.5F});
        for (int i = 0; i < crit.maxBanks; ++i) {
            const float cx = 1166.5F + 22.0F * static_cast<float>(i), cy = 783;
            Star(cx, cy, 10.0F, Fade(IM_COL32(24, 22, 16, 230), alpha));
            Star(cx, cy, 8.5F, Fade(Tint(IM_COL32(255, 219, 150, 255), palette), alpha));
            if (i >= crit.banks) Star(cx, cy + 0.5F, 5.5F, Fade(IM_COL32(32, 38, 38, 255), alpha));
        }
    }

    void EncounterBar(const Encounter& encounter, const Palette& palette, float alpha, int row) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Encounter);
        Anchor(Edge::Center);
        const float dy = -75.0F * static_cast<float>(row);
        Icon(encounter.icon, 795, 877.5F + dy, 50, EnemyInk(palette), alpha, kDrop);
        Caps(892, 878 + dy, 16, Upper(encounter.name), Fade(EnemyInk(palette), alpha), true, Align::Left, 1.0F, kDrop);
        Meter(643, 908 + dy, 1272, 923 + dy, encounter.health, EnemyInk(palette), alpha, false, {.top = 4});
    }

    void ExperienceMeter(const Experience& xp, const Palette& palette, float alpha) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Experience);
        Anchor(Edge::Center);
        auto* list = fo4::Canvas();
        const float barAlpha = xp.levelUp ? alpha * 0.5F : alpha;
        const auto hud = Fade(palette.hud, barAlpha);
        const auto gold = Fade(Tint(theme::Gold, palette), barAlpha);
        constexpr float kX0 = 792, kX1 = 1095, kTop = 830, kBottom = 842, kTip = 10;
        const auto arrow = [&](float right, ImU32 color, float grow) {
            const float mid = (kTop + kBottom) / 2;
            list->AddRectFilled(fo4::Stage(kX0 - grow, kTop - grow), fo4::Stage(right, kBottom + grow), color);
            list->AddTriangleFilled(fo4::Stage(right, kTop - grow), fo4::Stage(right + kTip + grow, mid), fo4::Stage(right, kBottom + grow), color);
        };
        arrow(kX1, Fade(kTrack, barAlpha), 0);
        const float fill = fusionui::screens::hud::RollExperience(xp.from, xp.to, xp.age).fill;
        const float right = kX0 + (kX1 - kX0) * std::clamp(fill, 0.0F, 1.0F) - (fill < 1.0F ? kTip : 0.0F);
        if (fill > 0) {
            for (int g = 9; g >= 1; --g) {
                const float k = static_cast<float>(g - 1) / 8.0F;
                arrow(right, Fade(Tint(theme::Gold, palette), barAlpha * (0.30F - 0.28F * k) * 0.35F), static_cast<float>(g));
            }
            const int first = list->VtxBuffer.Size;
            arrow(right, gold, 0);
            ImGui::ShadeVertsLinearColorGradientKeepAlpha(list, first, list->VtxBuffer.Size, fo4::Stage(kX0, kTop), fo4::Stage(right + kTip, kTop),
                                                          Fade(Tint(theme::GoldLight, palette), barAlpha), gold);
        }
        if (xp.levelUp) {
            namespace layout = core::hud::styles;
            constexpr float kArtY = layout::kFo76LevelUpArtY, kHalf = layout::kFo76LevelUpArtSize / 2, kHalfWide = kHalf * 316 / 230;
            if (xp.movie) styles::hudDraw::MarkLevelUpMovie(fo4::Stage(959 - kHalfWide, kArtY - kHalf), fo4::Stage(959 + kHalfWide, kArtY + kHalf));
            else if (icons::HasArt("hud.levelup")) Icon("hud.levelup", 959, kArtY, layout::kFo76LevelUpArtSize, palette.hud, alpha, kDrop);
            else Icon("hud.levelup", 959, kArtY, 64, palette.hud, alpha * 0.5F, kDrop);
            Caps(957, layout::kFo76LevelUpTextY, 41, fusionhud::i18n::Text("$LEVEL UP", "LEVEL UP"), Fade(palette.hud, alpha), true, Align::Center, 0.6F, kDrop);
            if (!xp.hint.empty()) PadCaps(957, layout::kFo76LevelUpHintY, 15.5F, xp.hint, Fade(palette.hud, alpha), true, Align::Center, 0.4F, kDrop);
            return;
        }
        Caps(781, 803, 15.5F, std::vformat(fusionhud::i18n::Text("$FusionHUD_LevelNumberCaps", "LEVEL {}"), std::make_format_args(xp.level)), gold, true, Align::Left, 0.4F, kDrop);
        if (xp.gained > 0) Caps(1106, 801, 18.5F, std::format("XP  +{:04}", xp.gained), gold, true, Align::Right, 0.4F, kDrop);
    }

    void HoldPrompt(const Hold& hold, const Palette& palette, float alpha) {
        fusionhud::weaponlayout::PromptPart part(hold.progress >= 0);
        // A plain rollover shows as an item: one layout beside the reticle; only a hold draws the ring.
        if (hold.progress < 0) {
            fusionui::fo76::hud::ItemHoverDetails({.name = hold.title, .key = hold.key, .action = hold.action, .crime = hold.crime, .pad = hold.pad,
                                                   .secondKey = hold.secondKey, .secondAction = hold.secondAction, .secondPad = hold.secondPad,
                                                   .extra = hold.extra},
                                                  palette, alpha);
            return;
        }
        Anchor(Edge::Center);
        auto* list = fo4::Canvas();
        const auto hud = Fade(hold.crime ? WarningInk(palette) : Tint(theme::Ink, palette), alpha);
        // Keyboard ring at 1.25 scale (r ~21), title cap 20.5.
        Caps(1175, 551, 20.5F, Upper(hold.title), Fade(hold.crime ? WarningInk(palette) : Tint(theme::Gold, palette), alpha), true, Align::Left,
             0.6F, kDrop);
        const auto center = fo4::Stage(1225, 597);
        constexpr float kRadius = 21.25F;
        if (hold.progress >= 0) list->AddCircle(center, fo4::Px(kRadius), Fade(kBlack, alpha * 0.35F), 0, fo4::Px(3.0F));
        const float progress = std::clamp(hold.progress, 0.0F, 1.0F);
        if (progress > 0) {
            constexpr float kTau = 6.2831853F;
            list->PathArcTo(center, fo4::Px(kRadius), -kTau / 4, -kTau / 4 + kTau * progress, 48);
            list->PathStroke(hud, 0, fo4::Px(3.0F));
        }
        KeyCaps(1225, 589, 16, core::hud::styles::HintKey(hold.key), hold.pad, hud, Align::Center, kDrop);
        Caps(1249, 588, 17, Upper(hold.action), hud, true, Align::Left, 0.6F, kDrop);
        if (!hold.secondAction.empty()) {
            KeyCaps(1225, 627, 16, core::hud::styles::HintKey(hold.secondKey), hold.secondPad, hud, Align::Center, kDrop);
            Caps(1249, 626, 17, Upper(hold.secondAction), hud, true, Align::Left, 0.6F, kDrop);
        }
    }

    void MagickaBar(const Magicka& magicka, const Palette& palette, float alpha) {
        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Magicka);
        core::hud::styles::MarkMagicka();
        Anchor(Edge::Left);
        const float a = alpha * magicka.alpha;
        const auto hud = Fade(palette.hud, a);
        constexpr float kInner0 = 118, kInner1 = 426, kTop = 1031, kBottom = 1039;
        Shifted moved(0, Minimal() ? 29.0F : 0.0F);
        Caps(73, 1025, 17, magicka.label.empty() ? "MP" : magicka.label, hud, false, Align::Left, 0.0F, kDrop);
        Panel(115, 1028, 429, 1042, Fade(kTrack, a), Fade(kBlack, a));
        const float fill = std::clamp(magicka.fill, 0.0F, 1.0F);
        const auto ink = MagickaInk(magicka, Mix(palette.hud, kBlack, 0.05F));
        if (fill > 0)
            Fill(kInner0, kTop, kInner0 + (kInner1 - kInner0) * fill, kBottom, ink,
                 a * static_cast<float>(ink >> IM_COL32_A_SHIFT) / 255 * magicka.flashOpacity.value_or(1));
        if (!magicka.value.empty()) Caps(447, 1027, 18, magicka.value, hud, false, Align::Left, 0.0F, kDrop);
    }

    void Draw(const Frame& frame, const Palette& palette) {
        const float a = frame.alpha;
        const auto& fades = frame.fades;
        if (frame.magicka && !frame.powerArmor) fusionui::fo76::hud::MagickaBar(*frame.magicka, palette, a * fades.magicka);
        if (!frame.powerArmor) fusionui::fo76::hud::HealthGroup(frame.health, palette, a, fades);
        if (!frame.powerArmor) ModNeedsRow(frame, palette, a * fades.needs);
        if (!frame.powerArmor) fusionui::fo76::hud::RightGroup(frame.right, palette, a, fades);
        else if (const auto [right, armored] = screens::hud::PowerArmorEffects(frame.right, fades); !right.effects.empty())
            fusionui::fo76::hud::RightGroup(right, palette, a, armored);
        fusionui::fo76::hud::CompassGroup(frame.compass, CompassPalette(frame.compass, palette), a * fades.compass, frame.insideArea, frame.powerArmor, frame.areaAge);
        fusionui::fo76::hud::QuestTracker(frame.quests, palette, a * fades.quests);
        if (frame.enemy) fusionui::fo76::hud::EnemyGroup(*frame.enemy, palette, a, frame.stealth.has_value());
        if (frame.stealth)
            fusionui::fo76::hud::StealthBrackets(*frame.stealth, palette, a * fades.stealth, frame.enemy ? VehicleStep(*frame.enemy) : 0.0F);
        if (frame.enemy || frame.stealth)
            fusionui::styles::hudDraw::ReserveNotice(core::hud::styles::kFo76EnemyBlockBottom, core::hud::styles::NoticeGroup::Center);
        if (frame.crit) fusionui::fo76::hud::CritMeter(*frame.crit, palette, a);
        for (int row = 0; row < static_cast<int>(frame.encounters.size()); ++row)
            fusionui::fo76::hud::EncounterBar(frame.encounters[row], palette, a, row);
        if (frame.xp) fusionui::fo76::hud::ExperienceMeter(*frame.xp, palette, a * fades.xp);
        if (frame.hold) fusionui::fo76::hud::HoldPrompt(*frame.hold, palette, a);
    }
}
