#include "styles/WeaponPart.h"
#include "styles/ConditionPresentation.h"
#include "styles/ConditionFill.h"
#include "styles/starfield/Hud.h"
#include "styles/starfield/Palette.h"
#include "styles/Controls.h"
#include "core/HudStyles.h"
#include "hud/HudRules.h"
#include "styles/HudCrosshair.h"
#include "styles/HudWidgets.h"
#include "core/StarfieldHudTimings.h"
#include "hud/UiText.h"
#include "fusionui/Colorblind.h"

#include <atomic>
#include <format>
#include <numbers>
#include <optional>

namespace fusionui::styles::starfield {
    namespace {
        using namespace hudDraw;
        constexpr float pi = std::numbers::pi_v<float>;
        constexpr float watchX = 162.55F / 1.5F, watchY = 942.35F / 1.5F;

        constexpr float kMagickaRow = 26;

        constexpr ImU32 sfRed = kRed;
        ImU32 HostileRed() { return uicolors::Color(uicolors::Role::Enemy, colorblind::Recolor(colorblind::Role::Hostile, sfRed)); }
        std::atomic<bool> starfieldScheme{};

        // Flash GlowFilter (blur 10, strength 0.7 on the Health / Boost fills) as stacked translucent rects.
        void Glow(float x, float y, float width, float height, ImU32 ink, float strength = 0.7F) {
            if (width <= 0) return;
            for (int i = 1; i <= 3; ++i) {
                const float grow = static_cast<float>(i) * 1.1F;
                kit::Canvas()->AddRectFilled(At(x - grow, y - grow), At(x + width + grow, y + height + grow),
                                             Fade(ink, strength * 0.16F * static_cast<float>(4 - i) / 3), Px(grow));
            }
        }
        void GlowMeter(float x, float y, float width, float height, float value, ImU32 ink) {
            Meter(x, y, width, height, value, ink);
            Glow(x, y, width * std::clamp(value, 0.0F, 1.0F), height, ink);
        }
        void SoftLabel(float x, float y, std::string_view text, ImU32 ink, Align align) {
            const float alpha = static_cast<float>(ink >> IM_COL32_A_SHIFT) / 255;
            Text(x, y, 8, text, Fade(ink, alpha * 0.8F), align, true, 0, 0.2F);
        }
        // A mission marker's icon without a colour of its own takes Starfield's cyan (the colorblind palette's quest colour);
        // its text stays HUD ink.
        ImU32 MarkerInk(const CompassMarker& marker, const Palette& palette) {
            const bool quest = marker.icon.starts_with("compass.quest");
            return quest && !marker.color && !marker.hostile ? colorblind::Recolor(colorblind::Role::Quest, kQuest) : CompassInk(marker, palette);
        }
        void ArcText(ImVec2 centre, float radius, float size, std::string_view text, ImU32 ink) {
            auto* list = kit::Canvas();
            auto* font = Font(true);
            const float pixels = Px(size * core::styles::FontEm(modern::theme::Family::Starfield, true));
            float along = -TextWidth(size, text, true) / 2;
            const char* end = text.data() + text.size();
            for (const char* at = text.data(); at < end;) {
                const char* next = at + 1;
                while (next < end && (static_cast<unsigned char>(*next) & 0xC0) == 0x80) ++next;
                const std::string_view glyph{at, static_cast<std::size_t>(next - at)};
                const float width = TextWidth(size, glyph, true);
                const float angle = std::numbers::pi_v<float> / 2 - (along + width / 2) / radius;
                const ImVec2 pivot = At(centre.x + std::cos(angle) * radius, centre.y + std::sin(angle) * radius);
                const int first = list->VtxBuffer.Size;
                list->AddText(font, pixels, {pivot.x - Px(width) / 2, pivot.y - pixels / 2}, ink, glyph.data(), glyph.data() + glyph.size());
                const float turn = angle - std::numbers::pi_v<float> / 2, c = std::cos(turn), sn = std::sin(turn);
                for (int v = first; v < list->VtxBuffer.Size; ++v) {
                    auto& pos = list->VtxBuffer[v].pos;
                    const ImVec2 d{pos.x - pivot.x, pos.y - pivot.y};
                    pos = {pivot.x + d.x * c - d.y * sn, pivot.y + d.x * sn + d.y * c};
                }
                along += width;
                at = next;
            }
        }

        // Starfield stands the bottom-right vitals on a turned 3D card (BottomRightGroup's runtime3D transform): measured on
        // the captures they fall 3.4 degrees to the right at an even thickness, about the group's corner. Construct it after
        // the anchor is set; everything drawn while one is alive turns with it.
        class Slant {
        public:
            Slant() : first_(kit::Canvas()->VtxBuffer.Size), pivot_(At(1857.35F / 1.5F, 1023.15F / 1.5F)) {}
            Slant(const Slant&) = delete;
            Slant& operator=(const Slant&) = delete;
            ~Slant() {
                auto* list = kit::Canvas();
                constexpr float kAngle = 3.4F * pi / 180;
                const float c = std::cos(kAngle), s = std::sin(kAngle);
                for (int v = first_; v < list->VtxBuffer.Size; ++v) {
                    auto& pos = list->VtxBuffer[v].pos;
                    const ImVec2 d{pos.x - pivot_.x, pos.y - pivot_.y};
                    pos = {pivot_.x + d.x * c - d.y * s, pivot_.y + d.x * s + d.y * c};
                }
            }

        private:
            int first_;
            ImVec2 pivot_;
        };

        void Arc(float radius, float start, float end, ImU32 ink, float width) {
            auto* list = kit::Canvas();
            list->PathArcTo(At(watchX, watchY), Px(radius), start, end, 48);
            list->PathStroke(ink, 0, Px(width));
        }
        // HostilityIndicator_Legendary1..3_mc: a pennant (shape 188) per rank, stacked 8 units apart with a black
        // gap (shape 189); rank 1 is the single pennant raised 8. (x, y) is EnemyHealthAnimBase_mc's origin; movie units.
        void Pennant(float x, float y, int rank, ImU32 red, ImU32 shadow, float scale = 1 / 1.5F) {
            const auto piece = [&](float dx, float dy, ImU32 color) {
                const ImVec2 points[]{At(x + (27 + dx) * scale, y + (8 + dy) * scale), At(x + (-8 + dx) * scale, y + (8 + dy) * scale),
                                      At(x + (-8 + dx) * scale, y + (29 + dy) * scale), At(x + (9.45F + dx) * scale, y + (39 + dy) * scale),
                                      At(x + (27 + dx) * scale, y + (29 + dy) * scale)};
                kit::Canvas()->AddConvexPolyFilled(points, 5, color);
            };
            rank = std::clamp(rank, 1, 3);
            const float top = rank == 1 ? -8.0F : 0.0F;
            for (int i = 0; i < rank; ++i) piece(2, top + 2 - 8.0F * static_cast<float>(i), shadow);
            for (int i = 0; i < rank; ++i) {
                piece(0, top - 8.0F * static_cast<float>(i), red);
                if (i + 1 < rank) piece(0, top - 4 - 8.0F * static_cast<float>(i), Fade(kit::Black, static_cast<float>(red >> IM_COL32_A_SHIFT) / 255));
            }
        }
    }

    void SetScheme(bool starfield) { starfieldScheme = starfield; }
    bool Scheme() { return starfieldScheme.load(); }

    void HealthGroup(const Health& health, const Palette& colors, float alpha, const Fades& fades) {
        const auto palette = HealthPalette(colors, health);

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Health);
        Anchor(Edge::Right);
        const Slant slant;
        const float radsAlpha = alpha * fades.rads;
        constexpr float x = 1553.6F / 1.5F, y = 941.65F / 1.5F;
        // Under the bar, in the group's alpha: the health bar fades out while full.
        if (health.vehicle >= 0) {
            const auto vehicle = Fade(colors.hud, alpha);
            Meter(x, y + 18, 200, 4, health.vehicle, vehicle);
            Vehicle(x - 12, y + 20, 15, vehicle, VehicleArt::Shuttle);
        }
        alpha *= fades.hp;
        const auto ink = Fade(palette.hud, alpha);
        const float rads = std::clamp(health.rads, 0.0F, 1.0F);
        const float hp = std::clamp(health.hp, 0.0F, 1 - rads);
        const auto fill = Fade(HealthFillInk(colors, health), alpha);
        GlowMeter(x, y, 200, 8, hp, Fade(fill, health.flashOpacity.value_or(1)));
        if (const float healed = health.Healed(); healed > hp) Box(x + 200 * hp, y, 200 * (healed - hp), 8, Fade(fill, 0.45F));
        Box(x + 200 - rads * 200, y, rads * 200, 8, Fade(RadsInk(palette), alpha * health.radsFlashOpacity.value_or(1)));
        SoftLabel(x, 923.0F / 1.5F, fusionhud::i18n::Text("$FusionHUD_HealthCaps", "HEALTH"), ink, Align::Left);
        SoftLabel(x + 200, 923.0F / 1.5F, health.value, ink, Align::Right);
        if (health.glow > 0) {
            const auto glow = Fade(IM_COL32(142, 229, 57, 255), alpha);
            const float end = x + std::clamp(health.glow, 0.0F, health.hp) * 200;
            kit::Canvas()->PushClipRect(At(x, y), At(end, y + 8), true);
            for (float stripe = x - 8; stripe < end; stripe += 8) Line(stripe, y + 8, stripe + 7, y, glow, 2);
            kit::Canvas()->PopClipRect();
        }
        fusionui::fo4::hud::Part radiation(fusionui::fo4::hud::LayoutId::Radiation);
        Anchor(Edge::Right);
        if (health.radiation) Icon("hud.rads", x - 18, y + 4, 20, Fade(RadsInk(palette), radsAlpha));
        DotRow(health.dots, x + TextWidth(8, fusionhud::i18n::Text("$FusionHUD_HealthCaps", "HEALTH"), true, 0.2F) + 6, 923.0F / 1.5F + 5, 11, 14, ink);
        if (health.radsGained > 0)
            Text(x - 32, y - 3, 12, std::vformat(fusionhud::i18n::Text("$FusionHUD_RadsGained", "+{} RADS"), std::make_format_args(health.radsGained)), Fade(RadsInk(palette), radsAlpha), Align::Right);
    }

    void RightGroup(const Right& right, const Palette& palette, float alpha, const Fades& fades) {
        const bool iconHolderFree = right.equippedArt.empty() || !right.ammo;
        const fusionui::styles::ConditionPresentation display(right, iconHolderFree, true);

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Weapon);
        auto ink = Fade(palette.hud, alpha * fades.ammo);
        Anchor(Edge::Right);
        std::optional<Slant> slant(std::in_place);
        if (right.ammo) {
            // EquippedWeaponAmmo_tf ends at 1751 (right-aligned), VerticalDivider_mc at 1759.8, the total starts at 1768.9.
            auto clip = std::to_string(right.ammo->first) + (right.chambered ? "+1" : ""), reserve = std::to_string(right.ammo->second);
            if (right.leftAmmo) {
                clip = std::format("{} | {}", right.leftAmmo->first, clip);
                if (right.leftAmmo->second != right.ammo->second) reserve = std::format("{} | {}", right.leftAmmo->second, reserve);
            }
            Text(1751.0F / 1.5F, 967.4F / 1.5F, 20, clip, ink, Align::Right, true, 0, 0.4F);
            Box(1759.3F / 1.5F, 973.6F / 1.5F, 1 / 1.5F, 15.1F / 1.5F, ink);
            Text(1768.9F / 1.5F, 967.4F / 1.5F, 20, reserve, ink, Align::Left, true, 0, 0.2F);
            float nameEnd = 1751.0F / 1.5F - TextWidth(20, clip, true, 0.4F) - 8;
            // Grown left from EquippedWeaponIconHolder_mc's slot, which a side render is too long for.
            if (!right.equippedArt.empty()) {
                fusionhud::weaponlayout::Part picture(fusionhud::weaponlayout::Slot::Picture);
                const float x1 = nameEnd, y0 = 973.0F / 1.5F, y1 = 1018.0F / 1.5F;
                nameEnd = screens::hud::ArtEndingAt(right.equippedArt, x1 - 120, y0, x1, y1);
                ConditionArt(right.equippedArt, 1, nameEnd, y0, x1, y1, ink);
                nameEnd -= 8;
            }
            // Without the picture the condition row's weapon icon takes the holder on the left.
            const float nameStart = display.icon && iconHolderFree && right.condition >= 0 ? 1081.0F : nameEnd - 180;
            Text(nameEnd, 970.0F / 1.5F, 11, right.ammoName, ink, Align::Right, true, nameEnd - nameStart, 0.2F);
        }
        if (right.condition >= 0) {
            fusionhud::weaponlayout::Part layer(fusionhud::weaponlayout::Slot::Condition);
            ink = Fade(palette.hud, alpha * fades.condition);
            // EquippedWeaponIconHolder_mc (51 x 45 at 1567, 973); Starfield has no condition, so its row sits below the counts.
            if (display.icon && iconHolderFree) Weapon(right, 1592.7F / 1.5F, 995.7F / 1.5F, 34, ink);
            else if (display.icon) Weapon(right, 1012, 701, 24, ink);
            if (display.text) Text(display.swap ? 1241.0F : 1036.0F, 696, 8, fusionhud::i18n::Text("$FusionHUD_ConditionCaps", "CONDITION"), ink, Align::Left, true,
                                   display.swap ? 34.0F : 0.0F, 0.2F);
            if (!display.percent.empty()) Text(display.swap ? 1036.0F : 1241.0F, 696, 9, display.percent, ink, Align::Left, false, display.swap ? 68.0F : 34.0F);
            for (const auto& span : screens::hud::ConditionSpans(right, 1108, 1236, 6)) {
                const auto condition = screens::hud::ConditionMeter(span.condition);
                const bars::Mirror mirror(bars::WeaponReversed(false) && !span.art, At((span.x0 + span.x1) / 2, 701).x);
                if (span.art) {
                    ConditionArt(*span.art, span.condition, span.x0, 690, span.x1, 714, ink);
                } else if (span.threshold > 0 && span.condition <= 1) {
                    Meter(span.x0, 701, span.x1 - span.x0, 5, 0, ink);
                    fusionui::styles::ConditionFill(kit::Canvas(), At(span.x0, 701), At(span.x1, 706), span.condition, span.threshold, ink, ink);
                } else {
                    Meter(span.x0, 702, span.x1 - span.x0, 3, condition.fill, ink);
                    if (condition.overRepaired) Line(span.x0, 696, span.x1, 696, ink, 1.5F);
                }
            }
        }
        const float lift = core::hud::styles::MagickaDrawn() ? kMagickaRow : 0.0F;
        const bool needs = right.hunger >= 0 || right.thirst >= 0 || right.sleep >= 0 || right.hygiene >= 0 || !right.readouts.empty();
        ink = Fade(palette.hud, alpha * fades.overheat);
        if (right.overheat >= 0) {
            const float up = lift + (needs ? 37.0F : 0.0F) + (right.readouts.empty() ? 0.0F : 20.0F);
            GlowMeter(1553.0F / 1.5F, 888.7F / 1.5F - up, 200, 13.33F, right.overheat, ink);
            Text(1553.2F / 1.5F, 870.2F / 1.5F - up, 8, fusionhud::i18n::Text("$FusionHUD_Heat", "HEAT"), Fade(ink, 0.8F), Align::Left, true, 0, 0.2F);
        }
        slant.reset();
        if (right.explosives >= 0) {
            // Its own slant, as the needs row below: the piece then measures the tilted counter.
            fusionui::fo4::hud::Part grenades(fusionui::fo4::hud::LayoutId::Grenades);
            Slant grenadeSlant;
            ink = Fade(palette.hud, alpha * fades.explosives);
            // EquippedGrenadeIcon_mc left of VerticalDivider2_mc, EquippedGrenadeCount_tf after it.
            ExplosiveIcon(right, 1740.4F / 1.5F, 1014.2F / 1.5F, 20 / 1.5F, ink);
            Box(1759.3F / 1.5F, 1006.6F / 1.5F, 1 / 1.5F, 15.1F / 1.5F, ink);
            const auto count = std::to_string(right.explosives);
            Text(1768.9F / 1.5F, 1002.2F / 1.5F, 17.33F, count, ink, Align::Left, true, 0, 0.4F);
            // After the count: left of the icon is the equipped weapon's picture.
            const float nameX = 1768.9F / 1.5F + TextWidth(17.33F, count, true, 0.4F) + 6;
            Text(nameX, 1007.0F / 1.5F, 10, right.explosiveName, ink, Align::Left, true, 1276 - nameX, 0.2F);
        }
        if (needs) {
            // Its own slant about its own pivot, so a moved row tilts as it did in place; the slant ends before the
            // piece, which then measures the tilted row.
            fusionui::fo4::hud::Part needsPart(fusionui::fo4::hud::LayoutId::Needs);
            Anchor(Edge::Right);
            Slant needsSlant;
            // One row, halves of Health_mc's 200-unit width, or thirds and quarters with sleep and hygiene.
            const int sleepSlots = right.sleep >= 0 ? 1 : 0, hygieneSlots = right.hygiene >= 0 ? 1 : 0;
            const int slots = 2 + sleepSlots + hygieneSlots;
            const float step = 208.0F / static_cast<float>(slots), left = 1553.6F / 1.5F;
            const auto plain = Fade(palette.hud, alpha * fades.needs), sleepy = Fade(StrainInk(SleepStrain(right.sleep), palette), alpha * fades.needs);
            const auto strained = [&](float value) { return Fade(StrainInk(NeedStrain(value), palette), alpha * fades.needs); };
            for (const auto [key, value, x, color] : {std::tuple{"hud.hunger", right.hunger, left, strained(right.hunger)},
                                                      {"hud.thirst", right.thirst, left + step, strained(right.thirst)},
                                                      {"effect.sleep", SleepFill(right.sleep), left + 2 * step, sleepy},
                                                      {"hud.hygiene", right.hygiene, left + static_cast<float>(slots - 1) * step, plain}}) {
                if (value < 0) continue;
                Icon(key, x + 9, 597 - lift, 18, color);
                const bars::Mirror mirror;
                GlowMeter(x + 22, 595 - lift, step - 30, 4, value, color);
            }
        }
        if (!right.readouts.empty()) {
            // A row of their own over the needs, ending where that row ends, slanted as it is.
            fusionui::fo4::hud::Part readoutsPart(fusionui::fo4::hud::LayoutId::Readouts);
            Anchor(Edge::Right);
            Slant readoutsSlant;
            const auto plain = Fade(palette.hud, alpha * fades.needs);
            const float end = 1553.6F / 1.5F + 208.0F;
            Readouts(right.readouts, end - Readouts(right.readouts, 0, 0, 10, plain, true, false), 578 - lift, 10, plain, true);
        }
        Anchor(Edge::Left);
        ink = Fade(ApInk(palette), alpha * fades.ap);
        {
            fusionui::fo4::hud::Part ap(fusionui::fo4::hud::LayoutId::Ap);
            // O2Anim_mc: a 68..90-unit band over the dial's lower half.
            const float end = pi - pi * ApAfterQueue(right);
            // About the dial: the band has no track of its own to measure.
            std::optional<bars::Mirror> mirror(std::in_place, bars::g_reverse, At(watchX, watchY).x);
            if (end < pi) {
                Arc(53.2F, pi, end, Fade(ink, 0.1F), 19.8F);
                Arc(53.2F, pi, end, Fade(ink, 0.16F), 16.8F);
                Arc(53.2F, pi, end, Fade(ink, right.flashOpacity.value_or(1)), 14.8F);
            }
            if (const float spent = pi - pi * std::clamp(right.ap, 0.0F, 1.0F); !right.apCosts.empty() && spent < end)
                Arc(53.2F, end, spent, Fade(ink, 0.35F), 14.8F);
            // The far end of the band that fatigue took, as rads on HP.
            if (const float fatigue = std::clamp(right.fatigue, 0.0F, 1.0F); fatigue > 0)
                Arc(53.2F, pi * fatigue, 0.0F, Fade(RadsInk(palette), alpha * fades.ap), 14.8F);
            mirror.reset();
            Text(watchX - 53.3F, 617.1F, 8, fusionhud::i18n::Text("$FusionHUD_AP", "AP"), ink, Align::Center, true, 0, 0.2F);
            Text(watchX + 52.7F, 617.1F, 8, "CO2", ink, Align::Center, true, 0, 0.2F);
        }
        fusionui::fo4::hud::Part effectsPart(fusionui::fo4::hud::LayoutId::Effects);
        Anchor(Edge::Left);
        ink = Fade(palette.hud, alpha * fades.needs);
        if (right.feral >= 0) {
            Text(46, 507, 11, fusionhud::i18n::Text("$FusionHUD_Feral", "FERAL"), ink);
            const bars::Mirror mirror;
            Meter(95, 520, 122, 3, right.feral, ink);
        }
        for (std::size_t i = 0; i < right.effects.size(); ++i) {
            const auto& effect = right.effects[i];
            const float x = 211 + static_cast<float>(i % 8) * 26;
            // The first row's icons stand on the watch disc's bottom (radius 74); later rows stack above.
            const float y = watchY + 74 - 9 - static_cast<float>(i / 8) * 31;
            const auto color = Fade(effect.negative ? WarningInk(palette) : palette.hud, alpha * fades.effects);
            Icon(effect.icon, x, y, 18, color);
            if (effect.remaining >= 0) Meter(x - 9, y + 13, 18, 2, effect.remaining, color);
            if (effect.count > 1) Text(x + 8, y + 1, 10, std::to_string(effect.count), color);
        }
    }

    void CompassGroup(const Compass& compass, const Palette& palette, float alpha, bool insideArea, bool, float areaAge) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Compass);
        Anchor(Edge::Left);
        const auto ink = Fade(palette.hud, alpha);
        auto* list = kit::Canvas();
        if (!compass.dial) {
            const auto face = At(watchX, watchY);
            // WatchFaceComponent_mc settled: black disc at 50% under a 10-unit soft shadow, grey rim at 20%.
            for (int i = 3; i >= 1; --i)
                list->AddCircleFilled(face, Px(74 + static_cast<float>(i) * 1.6F), Fade(kit::Black, alpha * 0.06F * static_cast<float>(4 - i)), 96);
            list->AddCircleFilled(face, Px(74), Fade(kit::Black, alpha * 0.5F), 96);
            list->AddCircle(face, Px(74), Fade(IM_COL32(103, 103, 103, 255), alpha * 0.2F), 96, Px(2));
            // WatchPointerRotationClip_mc / WatchInertiaRotationClip_mc: 60 rim ticks, long at the quarters; no letters.
            list->AddCircle(face, Px(64.3F), ink, 96, Px(1));
            for (int tick = 0; tick < 60; ++tick) {
                const float angle = (static_cast<float>(tick) * 6 - compass.heading - 90) * pi / 180;
                const float c = std::cos(angle), s = std::sin(angle);
                if (tick == 0) {
                    const float side = 2 / 43.5F;
                    const ImVec2 house[]{At(watchX + c * 44, watchY + s * 44), At(watchX + std::cos(angle + side) * 42.5F, watchY + std::sin(angle + side) * 42.5F),
                                         At(watchX + std::cos(angle + side) * 40, watchY + std::sin(angle + side) * 40),
                                         At(watchX + std::cos(angle - side) * 40, watchY + std::sin(angle - side) * 40),
                                         At(watchX + std::cos(angle - side) * 42.5F, watchY + std::sin(angle - side) * 42.5F)};
                    list->AddConvexPolyFilled(house, 5, ink);
                    continue;
                }
                const bool major = tick % 15 == 0;
                const float inner = major ? 38.8F : 41.4F;
                Line(watchX + c * inner, watchY + s * inner, watchX + c * 43.5F, watchY + s * 43.5F, Fade(ink, major ? 1.0F : 0.6F), major ? 1.33F : 0.7F);
            }
            // DayCycle_mc shows the planet; here the place.
            if (!compass.place.empty() || !compass.placeIcon.empty()) {
                MarkerIcon(compass.placeIcon.empty() ? "compass.location" : compass.placeIcon, watchX, watchY - 4, 30, ink);
                ArcText({watchX, watchY}, 31, 8, Upper(compass.place), ink);
            }
        }
        const auto foot = [&](float position) { return fusionhud::helmetdial::Foot(*compass.dial, position, At, {640, 360}); };
        // The helmet's dial has more room than the watch's rim.
        const float grow = compass.dial ? 1.6F : 1.0F;
        // OutlineIconsWidget: mission markers ride the 111-unit rim.
        for (const auto& marker : compass.markers) {
            const float angle = (std::clamp(marker.position, -1.0F, 1.0F) * kCompassHalfView - 90) * pi / 180;
            float x = watchX + std::cos(angle) * 74, y = watchY + std::sin(angle) * 74;
            const auto color = Fade(compass.dial ? CompassInk(marker, palette) : MarkerInk(marker, palette), alpha * marker.alpha * UndiscoveredAlpha(marker));
            constexpr auto style = fusionhud::hudrules::CompassStyle::kStarfield;
            const bool dot = marker.icon == "compass.enemy";
            const float size = dot ? fusionhud::hudrules::CompassSizes(style).enemy : grow * (marker.isLocation ? 11 * marker.scale
                               : marker.frame == "Corpse" ? fusionhud::hudrules::CompassSizes(style).icon * fusionhud::hudrules::CorpseMarkerScale(style)
                                                          : fusionhud::hudrules::CompassSizes(style).icon);
            if (compass.dial) {
                const auto at = foot(marker.position);
                x = at.x, y = at.y - 13;
            }
            if (const auto mark = CompassMarkKey(marker); !mark.empty()) icons::Draw(list, mark, At(x, y), Px(compass.dial ? 22.0F : 18.0F), color);
            else if (dot) list->AddCircleFilled(At(x, y), Px(size / 2), color);
            else MarkerIcon(marker.icon, x, y, size, color);
            if (!marker.isLocation) HeightArrow(list, At, x, y - size / 2, y + size / 2, marker.height, 2, color);
        }
        const float textSize = compass.dial ? 13.0F : 9.0F;
        const auto inside = [&](const CompassMarker& marker, int row) -> ImVec2 {
            if (compass.dial) {
                const auto at = foot(marker.position);
                return {at.x, at.y - 34 - static_cast<float>(row) * 15};
            }
            const float angle = (std::clamp(marker.position, -1.0F, 1.0F) * kCompassHalfView - 90) * pi / 180, radius = 57 - static_cast<float>(row) * 10;
            return ImVec2{watchX + std::cos(angle) * radius, watchY + std::sin(angle) * radius};
        };
        const auto x = [&](const CompassMarker& marker) { return inside(marker, 0).x; };
        const auto width = [&](const CompassMarker& marker, const std::string& text) {
            return TextWidth(textSize, text) + CompassArrowWidth(marker, textSize) + static_cast<float>(marker.titleStars) * (textSize + 1);
        };
        CompassTexts(compass.markers, x, width, [&](const CompassMarker& marker, const std::string& text, int row) {
            const auto color = Fade(CompassInk(marker, palette), alpha * marker.alpha * UndiscoveredAlpha(marker));
            const auto at = inside(marker, row);
            const float y = at.y - textSize * 5 / 9, left = at.x - width(marker, text) / 2;
            Text(left, y, textSize, text, color);
            const float after = left + TextWidth(textSize, text);
            CompassArrow(list, At, after, y + textSize * 5 / 9, textSize, marker.arrow, compass.chevrons, color);
            for (int i = 0; i < marker.titleStars; ++i)
                Icon("legendary.star", after + CompassArrowWidth(marker, textSize) + textSize * 5 / 9 + static_cast<float>(i) * (textSize + 1), y + textSize * 5 / 9, textSize, color);
        });
        const ImVec2 caption = compass.dial ? foot(0) : ImVec2{watchX, 686};
        Text(caption.x, caption.y + 19, compass.dial ? 13.0F : 10.0F, fusionhud::i18n::Text("$FusionHUD_ObjectiveArea", "OBJECTIVE AREA"), Fade(ink, AreaCaptionAlpha(insideArea, areaAge)), Align::Center);
    }

    void QuestTracker(const std::vector<Quest>& quests, const Palette& palette, float alpha) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Quests);
        Anchor(Edge::Left);
        // hudmessagesmenu QuestTextWidget: a 58-unit faction tile and a 380-unit title tile 1 apart, both black at 154/256,
        // MissionStatus_tf (16, grey) over QuestName_tf (22); each QuestObjectiveText on its own 380 plate below, 2 apart.
        // All $MAIN_Font_Bold, upper case.
        constexpr float kX = 42.5F / 1.5F, kTile = 58 / 1.5F, kTitleX = kX + 59 / 1.5F, kWidth = 380 / 1.5F;
        const auto ink = Fade(Ink(kWhite, palette.hud), alpha), caption = Fade(Ink(kGrey, palette.hud), alpha);
        const auto backer = Fade(modern::theme::SchemeFill(kBacker), alpha);
        float y = BelowClock(false, 75.05F / 1.5F);
        bool first = true;
        for (const auto& quest : quests) {
            const auto mark = [&](float centre, float size) {
                if (quest.event) Icon("hud.quest", kX + kTile / 2, centre, size, caption);
                else QuestMark(quest, kX + kTile / 2, centre, size, caption);
            };
            bool marked = !quest.title.empty() || quest.timer >= 0;
            if (marked) {
                auto* list = kit::Canvas();
                list->ChannelsSplit(2);
                list->ChannelsSetCurrent(1);
                const float titleTop = first ? y + 28 / 1.5F : y + 12 / 1.5F;
                if (first) Text(kTitleX + 13 / 1.5F, y + 8.8F / 1.5F, 16 / 1.5F, fusionhud::i18n::Text("$FusionHUD_MissionStatus", "MISSION STATUS"), caption, Align::Left, true, 230);
                const float bottom = QuestTimer(kTitleX + 13 / 1.5F, Wrapped(kTitleX + 13 / 1.5F, titleTop, 22 / 1.5F, 345 / 1.5F, Upper(quest.title), ink, true, Align::Left),
                                                12, 345 / 1.5F, quest.timer, caption, WarningInk(palette), Align::Left, true);
                mark(y + kTile / 2, 25);
                const float height = std::max(first ? kTile : 30 / 1.5F + 22 / 1.5F, bottom - y + 4);
                list->ChannelsSetCurrent(0);
                Box(kX, y, kTile, height, backer);
                Box(kTitleX, y, kWidth, height, backer);
                list->ChannelsMerge();
                y += height + 4 / 1.5F;
            }
            for (const auto& objective : quest.objectives) {
                const auto text = Upper(fusionhud::hudrules::ObjectiveLine(objective));
                const bool alert = !objective.alert.empty();
                const float rows = WrappedHeight(12, 346 / 1.5F, text, true) + (alert ? WrappedHeight(10.2F, 346 / 1.5F, Upper(objective.alert), true) : 0) +
                                   ObjectiveMeterHeight(objective, 12);
                const float plate = std::max(39 / 1.5F, rows + 12);
                Box(kTitleX, y, kWidth, plate, backer);
                if (!std::exchange(marked, true)) {
                    Box(kX, y, kTile, plate, backer);
                    mark(y + plate / 2, 18);
                }
                float top = Wrapped(kTitleX + 17 / 1.5F, y + (plate - rows) / 2 + 1, 12, 346 / 1.5F, text, ObjectiveInk(objective, ink, WarningInk(palette)), true, Align::Left);
                if (alert)
                    top = Wrapped(kTitleX + 17 / 1.5F, top, 10.2F, 346 / 1.5F, Upper(objective.alert),
                                  Fade(WarningInk(palette), alpha * fusionhud::hudrules::AlertPulse(ImGui::GetTime())), true, Align::Left);
                ObjectiveMeter(kTitleX + 17 / 1.5F, top, 200 / 1.5F, 12, objective, ink, Align::Left);
                y += plate + 2;
            }
            y += 8;
            first = false;
        }
        if (alpha > 0 && !quests.empty()) ReserveNotice(y);
    }

    void StealthBrackets(const Stealth& stealth, const Palette& palette, float alpha) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Stealth);
        Anchor(Edge::Center);
        // StealthMeter_BG: a solid 238 x 30 plate per state
        // carrying black 20-pt text. It fills out from the middle as the player is exposed.
        const auto plate = stealth.level == StealthLevel::Danger ?
                               WarningApart(palette.hud, colorblind::Recolor(colorblind::Role::Hostile, IM_COL32(255, 52, 26, 255))) :
                               StealthInk(stealth, palette);
        constexpr float kWidth = 158.7F;
        const float fill = kWidth * stealth.Exposure();
        Box(640 - kWidth / 2, 38, kWidth, 20, Fade(plate, alpha));
        Box(640 - kWidth / 2, 38, kWidth, 20, Fade(kit::Black, alpha * 0.25F));
        Box(640 - fill / 2, 38, fill, 20, Fade(plate, alpha));
        Text(640, 40, 13.33F, stealth.text, Fade(kit::Black, alpha), Align::Center);
    }

    void EnemyGroup(const Enemy& enemy, const Palette& palette, float alpha) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Enemy);
        if (!enemy.screenPosition) return;
        Anchor(Edge::Center);
        const auto display = ImGui::GetIO().DisplaySize;
        const auto stage = kit::hud::ScreenToStage({enemy.screenPosition->x * display.x, enemy.screenPosition->y * display.y});
        const float x = stage.x / Scale(), y = stage.y / Scale();
        const auto ink = Fade(palette.hud, alpha);
        const auto mark = Fade(enemy.color ? enemy.color : enemy.hostile ? HostileRed() : palette.hud, alpha);
        // EnemyHealthMeter_mc (hudmenu.swf) hangs off the target point; EnemyHealthAnimBase_mc sits at (-73, -34.65).
        const float baseX = x - 73 / 1.5F, baseY = y - 34.65F / 1.5F;
        const int rank = enemy.stars > 0 ? enemy.stars : enemy.legendary ? 1 : 0;
        if (rank > 0) {
            Pennant(baseX, baseY, rank, mark, Fade(kit::Black, alpha * 0.8F));
        } else {
            // HostilityIndicator_mc: shadow 166 (black 80%) under box 192, both at 0.6828.
            Box(x - 52.77F, y - 22.19F, 23.22F, 16.55F, Fade(kit::Black, alpha * 0.8F));
            Box(x - 53.67F, y - 23.1F, 23.21F, 16.55F, mark);
        }
        if (enemy.level >= 0)
            Text(x - 42.8F, y - 19.27F, 12.67F, std::to_string(enemy.level), enemy.hostile || enemy.color ? ink : Fade(kit::Black, alpha),
                 Align::Center, true, 24, 0.2F);
        constexpr float kMark = 12.7F;
        const float marks = (enemy.boss ? kMark : 0) + (enemy.skull ? kMark : 0);
        Text(x - 26.4F, y - 22.43F, 12.67F, enemy.name, ink, Align::Left, true, 104.7F - marks);
        if (enemy.boss) Icon("hud.team.leader", x + 79, y - 17.5F, 11, ink);
        if (enemy.skull) Icon(enemy.skullIcon, x + 79 - (enemy.boss ? kMark : 0), y - 17.5F, 11, mark);
        DotRow(enemy.dots, x + 90, y - 7.5F, 11, 14, ink);
        // EnemyHealthBarAnim_mc: black 80% track.
        Box(x - 26.33F, y - 8.77F, 111.53F, 3.34F, Fade(kit::Black, alpha * 0.8F));
        const auto bar = enemy.hostile ? uicolors::Color(uicolors::Role::Enemy, ink) : enemy.color ? ink : uicolors::Color(uicolors::Role::Friendly, ink);
        const float health = std::clamp(enemy.health, 0.0F, 1.0F);
        const int segment = std::min(static_cast<int>(health * 4), 3);
        const auto shown = [&](float value) { return rank > 0 ? std::clamp(value * 4 - static_cast<float>(segment), 0.0F, 1.0F) : value; };
        if (enemy.preview >= 0) {
            const float kept = shown(enemy.preview);
            Box(x - 27.2F, y - 9.1F, 111.53F * kept, 2.67F, bar);
            Box(x - 27.2F + 111.53F * kept, y - 9.1F, 111.53F * (shown(health) - kept), 2.67F, Fade(bar, DamagePreviewBlink(ImGui::GetTime())));
        } else Box(x - 27.2F, y - 9.1F, 111.53F * shown(health), 2.67F, bar);
        if (rank > 0) {
            // EnemyHealthBarAnim_Legendary_mc: red reserve under the bar, cut in thirds, stepped by LEGENDARY_FRAME_SEGMENTS.
            static constexpr float reserve[]{0.0F, 0.3156F, 0.6495F, 1.0F};
            Box(x - 26.33F, y - 5.47F, 111.53F, 4.41F, Fade(kit::Black, alpha * 0.8F));
            Box(x - 27.2F, y - 5.13F, 111.53F * reserve[segment], 2.66F, Fade(uicolors::Color(uicolors::Role::Enemy, sfRed), alpha));
            for (const float third : {10.0F, 47.2F}) Box(x + third - 0.5F, y - 5.1F, 1.03F, 2.67F, Fade(kit::Black, alpha));
        }
        // A row under the bar (and the legendary reserve); the details under it step down for it.
        const float details = (rank > 0 ? y : y - 4) + (enemy.vehicle >= 0 ? 6.0F : 0.0F);
        if (enemy.vehicle >= 0) {
            const float row = rank > 0 ? y + 0.5F : y - 4;
            // The icon inside the bar's left end, clear of the rank pennant.
            Vehicle(x - 21.5F, row + 1.3F, 12, ink, VehicleArt::Shuttle);
            Meter(x - 14.5F, row, 98.83F, 2.67F, enemy.vehicle, bar);
        }
        if (!enemy.healthText.empty()) CompactDetailRow(x - 26.33F, details, 10, enemy.healthText, enemy.resistances, ink);
        if (!enemy.weapon.empty()) Text(x - 26.33F, details + 13, 10, enemy.weapon, ink, Align::Left, true, 111.53F);
    }

    void CritMeter(const Crit& crit, const Palette& palette, float alpha, float lift) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Crit);
        Anchor(Edge::Center);
        const auto ink = Fade(palette.hud, alpha);
        Text(640, 590 - lift, 12, fusionhud::i18n::Text("$FusionHUD_CriticalCaps", "CRITICAL"), ink, Align::Center);
        Meter(550, 616 - lift, 180, 4, crit.fill, Fade(ink, crit.flashOpacity.value_or(1)));
        for (int i = 0; i < crit.maxBanks; ++i)
            Icon(i < crit.banks ? "legendary.star" : "legendary.star.empty", 621 + static_cast<float>(i) * 19, 638 - lift, 13, ink);
    }

    void EncounterBar(const Encounter& encounter, const Palette& palette, float alpha, int row) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Encounter);
        Anchor(Edge::Center);
        const auto ink = Fade(palette.hud, alpha);
        const float dy = 40.0F * static_cast<float>(row);
        // Starfield has no boss bar or skull; its notable-enemy mark is the red rank-1 pennant.
        Pennant(430 - 9.5F / 1.5F, 163 - 15.5F / 1.5F + dy, 1, Fade(uicolors::Color(uicolors::Role::Enemy, sfRed), alpha), Fade(kit::Black, alpha * 0.8F));
        Text(640, 140 + dy, 16, encounter.name, ink, Align::Center, true, 380);  // under the location banner (54..120)
        Meter(450, 168 + dy, 380, 5, encounter.health, uicolors::Color(uicolors::Role::Enemy, ink));
    }

    void ExperienceMeter(const Experience& xp, const Palette& palette, float alpha) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Experience);
        Anchor(Edge::Center);
        using namespace core::hud::styles;
        // hudmessagesmenu.swf frames (30 fps, 1920 px stage: / 1.5 here); the poses' frame is 2 + age * 30.
        const bool settled = xp.age < 0;
        const int frame = settled ? 60 : 2 + static_cast<int>(std::floor(xp.age * 30 + 0.0001F));
        const auto ramp = [&](int from, int to) { return std::clamp(static_cast<float>(frame - from) / static_cast<float>(to - from), 0.0F, 1.0F); };
        if (!xp.levelUp) {
            // XPIncreaseWidget below the crosshair; widens to 110 px.
            const bool flicker = (frame >= 2 && frame < 8) || (frame >= 116 && frame <= 120);
            if (frame < 2 || frame > 120 || (flicker && frame % 2 != 0)) return;
            const float width = (flicker ? 20 : frame < 18 ? 20 + 90 * ramp(8, 18) : frame < 106 ? 110 : 110 - 90 * ramp(106, 115)) / 1.5F;
            constexpr float kCx = 640, kTop = 384, kHeight = 32 / 1.5F;
            Box(kCx - width / 2, kTop, width, kHeight, Fade(palette.hud, alpha * 0.55F));
            Box(kCx - width / 2, kTop, width * std::clamp(xp.to, 0.0F, 1.0F), kHeight,
                Fade(IM_COL32(255, 255, 255, 255), alpha * 0.8F * StarfieldAlpha(StarfieldXPBar, xp.age)));
            Text(kCx, kTop + 3, 16, std::format("{} XP", xp.gained), Fade(IM_COL32(56, 56, 56, 255), alpha * StarfieldAlpha(StarfieldXPText, xp.age)),
                 Align::Center, true, width);
            return;
        }
        // LevelUpWidget at top centre.
        constexpr float kCx = 640, kCy = 124, kRadius = 58 / 1.5F;
        auto* list = kit::Canvas();
        const float vignette = settled ? 0.74F : 0.74F * ramp(14, 22) * (1 - ramp(109, 150));
        for (int ring = 6; ring >= 1; --ring) {
            const float k = static_cast<float>(ring) / 6;
            list->AddEllipseFilled(At(kCx, kCy + 10), ImVec2{Px(130 / 1.5F * k), Px(95 / 1.5F * k)},
                                   Fade(kit::Black, alpha * vignette / 6));
        }
        if (!settled && frame >= 15 && frame <= 23)
            Line(kCx, kCy - kRadius * ramp(15, 23) * 2, kCx, kCy, Fade(palette.hud, alpha * (1 - ramp(19, 23))), 2 / 1.5F);
        const auto disc = StarfieldPose(StarfieldHundreds, xp.age);
        const float radius = kRadius * disc.scale;
        list->AddCircleFilled(At(kCx, kCy), Px(radius), Fade(kit::Black, alpha * disc.alpha * 0.6F), 48);
        list->AddCircle(At(kCx, kCy), Px(radius), Fade(palette.hud, alpha * disc.alpha), 48, Px(2));
        for (int tier = 1; tier <= std::min(xp.level / 100, 4); ++tier)
            list->AddCircle(At(kCx, kCy), Px(radius - 3.0F * static_cast<float>(tier)), Fade(palette.hud, alpha * disc.alpha * 0.6F), 48, Px(1));
        const auto bands = StarfieldPose(StarfieldTens, xp.age);
        const int tens = (xp.level / 10) % 10;
        for (int i = 0; i < tens; ++i) {
            const float y = kCy + 4 + (static_cast<float>(i) - static_cast<float>(tens - 1) / 2) * 4.5F * bands.scale;
            const float half = std::sqrt(std::max(0.0F, radius * radius * 0.81F - (y - kCy) * (y - kCy)));
            Box(kCx - half, y - 1.25F, half * 2, 2.5F, Fade(palette.hud, alpha * bands.alpha * 0.85F));
        }
        const auto stars = StarfieldPose(StarfieldOnes, xp.age);
        const int ones = xp.level % 10;
        const auto star = [&](float x, float y, float r, bool outline) {
            ImVec2 points[8];
            for (int p = 0; p < 8; ++p) {
                const float angle = static_cast<float>(p) * std::numbers::pi_v<float> / 4 - std::numbers::pi_v<float> / 2;
                const float reach = p % 2 == 0 ? r : r * 0.32F;
                points[p] = At(x + std::cos(angle) * reach, y + std::sin(angle) * reach);
            }
            const auto ink = Fade(IM_COL32(255, 255, 255, 255), alpha * stars.alpha);
            if (outline) return list->AddPolyline(points, 8, ink, ImDrawFlags_Closed, Px(1));
            for (int p = 0; p < 8; p += 2) list->AddTriangleFilled(points[(p + 7) % 8], points[p], points[p + 1], ink);
            list->AddCircleFilled(At(x, y), Px(r * 0.34F), ink);
        };
        const int count = std::max(ones, 1);
        for (int i = 0; i < count; ++i) {
            const float angle = (static_cast<float>(i) - static_cast<float>(count - 1) / 2) * 0.42F - std::numbers::pi_v<float> / 2;
            const float arc = count == 1 ? 0 : radius * 0.55F;
            star(kCx + std::cos(angle) * arc + stars.x, kCy - 8 + (count == 1 ? 0 : std::sin(angle) * arc + arc * 0.6F) + stars.y,
                 7 * stars.scale, ones == 0);
        }
        const auto label = StarfieldPose(StarfieldLevelText, xp.age);
        Text(kCx + label.x / 1.5F, kCy + 80 / 1.5F - 9 + label.y / 1.5F, 17.33F, std::vformat(fusionhud::i18n::Text("$FusionHUD_LevelNumberCaps", "LEVEL {}"), std::make_format_args(xp.level)),
             Fade(palette.hud, alpha * label.alpha), Align::Center);
        const float divider = settled ? 0 : ramp(46, 54) * (1 - ramp(54, 80));
        if (divider > 0) {
            const float half = 290 / 3.0F * ramp(46, 54);
            Line(kCx - half, kCy + 100 / 1.5F, kCx + half, kCy + 100 / 1.5F, Fade(palette.hud, alpha * divider * 0.6F), 1);
        }
        const float skill = settled ? 1 : (frame >= 47 ? 1.0F : 0.0F) * (1 - ramp(156, 170));
        const bool plateOn = settled || (frame >= 41 && (frame > 45 || frame % 2 == 1));
        const auto note = fusionhud::i18n::Text("$FusionHUD_SkillPointAvailable", "SKILL POINT AVAILABLE");
        const float noteWidth = TextWidth(12, note) + 12;
        if (plateOn) Box(kCx - noteWidth / 2, kCy + 118 / 1.5F - 8, noteWidth, 35 / 1.5F, Fade(kit::Black, alpha * 0.7F * (1 - ramp(156, 170))));
        Text(kCx, kCy + 118 / 1.5F - 4, 12, note, Fade(palette.hud, alpha * skill), Align::Center);
        if (!xp.hint.empty()) PadText(kCx, kCy + 118 / 1.5F + 19, 11, xp.hint, Fade(palette.hud, alpha * skill), Align::Center);
    }

    void HoldPrompt(const Hold& hold, const Palette& palette, float alpha) {

        fusionhud::weaponlayout::PromptPart part(hold.progress >= 0);
        Anchor(Edge::Center);
        // hudrolloveractivationwidget: Header_mc at (209.25, -281.95) from the screen centre, a white 423 x 30 title box
        // with the name in black at (17, 5.5); ButtonBars_mc right-aligned at (634.45, -221), buttons 205 apart.
        constexpr float kX = 640 + 209.25F / 1.5F, kY = 360 - 281.95F / 1.5F, kRight = 640 + 634.45F / 1.5F, kButtons = 360 - 221 / 1.5F;
        const auto ink = Fade(Ink(kWhite, palette.hud), alpha);
        if (!hold.title.empty()) {
            Box(kX, kY, 423 / 1.5F, 30 / 1.5F, ink);
            Text(kX + 17 / 1.5F, kY + (30 / 1.5F - 13 * core::styles::FontEm(modern::theme::Family::Starfield, true)) / 2, 13, Upper(hold.title),
                 Fade(hold.crime ? uicolors::Color(uicolors::Role::Warning, colorblind::Recolor(colorblind::Role::Hostile, sfRed)) : kInkOnLight, alpha), Align::Left, true, 380 / 1.5F);
        }
        const std::string key(core::hud::styles::HintKey(hold.key)), secondKey(core::hud::styles::HintKey(hold.secondKey));
        std::vector<std::string> extraKeys, extraActions;
        for (const auto& extra : hold.extra) {
            extraKeys.emplace_back(core::hud::styles::HintKey(extra.key));
            extraActions.push_back(HintAction(extra));
        }
        std::vector<fusionui::fo4::Hint> hints;
        for (std::size_t i = 0; i < hold.extra.size(); ++i) hints.push_back({hold.extra[i].pad, extraKeys[i].c_str(), extraActions[i].c_str()});
        if (!hold.secondAction.empty()) hints.push_back({hold.secondPad, secondKey.c_str(), hold.secondAction.c_str()});
        hints.push_back({hold.pad, key.c_str(), hold.action.c_str()});
        controls::StarfieldHints(hints, kButtons - 14.5F, ink, false, kRight, fusionui::fo4::Align::Right, core::hud::styles::PadShown(hold.pad));
        if (hold.progress > 0) Meter(kRight - 120, kButtons + 15, 120, 2, hold.progress, ink);
    }

    void CrosshairGroup(const Crosshair& crosshair, const Palette& palette, float alpha) {
        ReticleArt(crosshair, palette, alpha, 80.0F / 1.5F, "starfield.crosshair.pistol", "starfield.crosshair.unarmed",
                   "starfield.crosshair.interaction", "starfield.crosshair.command");
    }

    void MagickaBar(const Magicka& magicka, const Palette& palette, float alpha) {
        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Magicka);
        core::hud::styles::MarkMagicka();
        Anchor(Edge::Right);
        const Slant slant;
        const float a = alpha * magicka.alpha;
        const auto ink = Fade(palette.hud, a);
        constexpr float x = 1553.6F / 1.5F, y = 941.65F / 1.5F - kMagickaRow, label = 923.0F / 1.5F - kMagickaRow;
        GlowMeter(x, y, 200, 8, magicka.fill, Fade(MagickaInk(magicka, ink), magicka.flashOpacity.value_or(1)));
        SoftLabel(x, label, magicka.label.empty() ? fusionhud::i18n::Text("$FusionHUD_MagickaCaps", "MAGICKA") : magicka.label, ink, Align::Left);
        if (!magicka.value.empty()) SoftLabel(x + 200, label, magicka.value, ink, Align::Right);
    }

    void Draw(const Frame& frame, const Palette& palette) {
        const float alpha = frame.alpha;
        const auto& fades = frame.fades;
        starfield::CompassGroup(frame.compass, CompassPalette(frame.compass, palette), alpha * fades.compass, frame.insideArea, frame.powerArmor, frame.areaAge);
        if (frame.magicka && !frame.powerArmor) starfield::MagickaBar(*frame.magicka, palette, alpha * fades.magicka);
        if (!frame.powerArmor) starfield::HealthGroup(frame.health, palette, alpha, fades);
        if (!frame.powerArmor) starfield::RightGroup(frame.right, palette, alpha, fades);
        else if (const auto [right, armored] = PowerArmorEffects(frame.right, fades); !right.effects.empty()) starfield::RightGroup(right, palette, alpha, armored);
        starfield::QuestTracker(frame.quests, palette, alpha * fades.quests);
        if (frame.enemy) starfield::EnemyGroup(*frame.enemy, palette, alpha);
        if (frame.stealth) starfield::StealthBrackets(*frame.stealth, palette, alpha * fades.stealth);
        if (frame.crit) starfield::CritMeter(*frame.crit, palette, alpha, frame.compass.dial ? 35.0F : 0.0F);  // clear of the helmet's dial
        for (int row = 0; row < static_cast<int>(frame.encounters.size()); ++row)
            starfield::EncounterBar(frame.encounters[row], palette, alpha, row);
        if (frame.xp) starfield::ExperienceMeter(*frame.xp, palette, alpha * fades.xp);
        if (frame.hold) starfield::HoldPrompt(*frame.hold, palette, alpha);
    }
}
