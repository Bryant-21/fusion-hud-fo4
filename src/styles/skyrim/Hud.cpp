#include "styles/WeaponPart.h"
#include "styles/ConditionPresentation.h"
#include "styles/ConditionFill.h"
#include "styles/skyrim/Hud.h"
#include "styles/HudCrosshair.h"
#include "styles/HudWidgets.h"
#include "core/HudStyles.h"
#include "hud/HudRules.h"
#include "fusionui/GameIcons.h"
#include "hud/UiText.h"
#include "fusionui/Colorblind.h"

#include <format>

namespace fusionui::styles::skyrim {
    namespace {
        using namespace hudDraw;

        core::hud::styles::MeterPose Motion(std::size_t slot, float value, float penalty = 0, bool flashing = false) {
            struct Track {
                core::hud::styles::SkyrimMeter meter;
                core::hud::styles::MeterPose pose{};
                int frame{-1};
            };
            auto& track = common::ContextSlot<std::array<Track, 5>>()[slot];
            const int frame = ImGui::GetFrameCount();
            if (track.frame == frame) return track.pose;
            if (track.frame + 1 != frame) track.meter = {};
            track.frame = frame;
            if (value != 1) track.meter.Wake();
            track.pose = track.meter.Advance(value, penalty, ImGui::GetIO().DeltaTime, flashing);
            return track.pose;
        }

        // Measured from hudmenu.swf's render: meter frames are 60% opaque, fills are opaque glossy bars whose base
        // colour runs left -> middle -> right.
        constexpr ImU32 kBacking = IM_COL32(35, 32, 32, 153);
        constexpr ImU32 kSilver = IM_COL32(187, 188, 192, 153);
        struct Gloss { ImU32 left, mid, right; };
        constexpr Gloss kHealth{IM_COL32(101, 24, 24, 255), IM_COL32(204, 30, 30, 255), IM_COL32(101, 24, 24, 255)};
        constexpr Gloss kHealing{IM_COL32(178, 140, 140, 255), IM_COL32(230, 168, 168, 255), IM_COL32(178, 140, 140, 255)};
        constexpr Gloss kCondition{IM_COL32(78, 80, 84, 255), IM_COL32(168, 170, 174, 255), IM_COL32(110, 112, 116, 255)};
        constexpr Gloss kOverRepaired{IM_COL32(112, 84, 28, 255), IM_COL32(226, 184, 84, 255), IM_COL32(146, 108, 38, 255)};
        constexpr Gloss kStamina{IM_COL32(40, 130, 70, 255), IM_COL32(24, 98, 49, 255), IM_COL32(3, 55, 6, 255)};
        constexpr Gloss kMagicka{IM_COL32(24, 52, 122, 255), IM_COL32(48, 102, 204, 255), IM_COL32(16, 36, 96, 255)};
        constexpr Gloss kPenalty{IM_COL32(45, 6, 6, 255), IM_COL32(90, 12, 12, 255), IM_COL32(45, 6, 6, 255)};
        constexpr Gloss kEnemy{IM_COL32(127, 29, 29, 255), IM_COL32(157, 23, 23, 255), IM_COL32(127, 29, 29, 255)};

        ImU32 Mix(ImU32 a, ImU32 b, float t) {
            const auto channel = [&](int shift) {
                const float from = static_cast<float>((a >> shift) & 0xFF), to = static_cast<float>((b >> shift) & 0xFF);
                return static_cast<ImU32>(from + (to - from) * t + 0.5F) << shift;
            };
            return channel(IM_COL32_R_SHIFT) | channel(IM_COL32_G_SHIFT) | channel(IM_COL32_B_SHIFT) | channel(IM_COL32_A_SHIFT);
        }
        // A bar in the Custom scheme's color where one is picked, its ends as much darker as Skyrim's health bar's.
        Gloss Picked(uicolors::Role role, const Gloss& gloss) {
            const ImU32 mid = uicolors::Color(role, gloss.mid);
            if (mid == gloss.mid) return gloss;
            const ImU32 edge = Mix(mid, kit::Black, 0.5F);
            return {edge, mid, edge};
        }
        // The enemy bar's dark red; under a colorblind palette its hostile colour, the edges as much darker as Skyrim's.
        Gloss EnemyGloss() {
            const ImU32 mid = uicolors::Color(uicolors::Role::Enemy, colorblind::Recolor(colorblind::Role::Hostile, kEnemy.mid));
            if (mid == kEnemy.mid) return kEnemy;
            const ImU32 edge = Mix(mid, IM_COL32(0, 0, 0, 255), 0.19F);
            return {edge, mid, edge};
        }
        ImU32 Tone(const Gloss& gloss, float u) { return u < 0.5F ? Mix(gloss.left, gloss.mid, u * 2) : Mix(gloss.mid, gloss.right, u * 2 - 1); }

        struct Box { float x, y, w, h; };

        void GlossFill(const Box& box, float from, float to, const Gloss& gloss, float alpha) {
            from = std::max(from, box.x);
            to = std::min(to, box.x + box.w);
            const float split = box.x + box.w / 2, knee = box.y + box.h * 0.47F;
            auto* list = kit::Canvas();
            for (const auto [a, b] : {std::pair{from, std::min(to, split)}, std::pair{std::max(from, split), to}}) {
                if (b <= a) continue;
                const ImU32 l = Tone(gloss, (a - box.x) / box.w), r = Tone(gloss, (b - box.x) / box.w);
                const auto shade = [&](ImU32 c, ImU32 toward, float t) { return Fade(Mix(c, toward, t), alpha); };
                list->AddRectFilledMultiColor(At(a, box.y), At(b, knee), shade(l, kit::Black, 0.25F), shade(r, kit::Black, 0.25F),
                                              shade(r, IM_COL32_WHITE, 0.55F), shade(l, IM_COL32_WHITE, 0.55F));
                list->AddRectFilledMultiColor(At(a, knee), At(b, box.y + box.h), Fade(l, alpha), Fade(r, alpha),
                                              shade(r, kit::Black, 0.38F), shade(l, kit::Black, 0.38F));
            }
        }

        // hudmenu.swf shape 730, 424 x 29.4 units; its ends keep the art's proportions at any height, the middle stretches.
        struct MeterFrame {
            float x, y, w, s;
            MeterFrame(float left, float top, float width, float height) : x(left), y(top), w(width), s(height / 29.4F) {}
            float U(float u) const {
                if (u <= 0) return x + (u + 28.3F) * s;
                if (u >= 367.55F) return x + w - (395.85F - u) * s;
                return x + 28.3F * s + u / 367.55F * (w - 56.6F * s);
            }
            ImVec2 P(float u, float v) const { return At(U(u), y + (v + 55.6F) * s); }
            Box Fill() const { return {U(1), y + 7.8F * s, U(367.4F) - U(1), 17.3F * s}; }
            void Backing(float alpha) const {
                const ImVec2 points[]{P(-28.3F, -40.85F), P(-9.3F, -55.5F), P(376.8F, -55.5F), P(395.85F, -40.85F), P(376.95F, -26.2F),
                                      P(-9.3F, -26.2F)};
                kit::Canvas()->AddConvexPolyFilled(points, 6, Fade(kBacking, alpha));
            }
            void Trim(ImU32 ink) const {
                auto* list = kit::Canvas();
                const ImVec2 ring[]{P(-14.9F, -40.9F), P(-1.7F, -51.9F), P(369.3F, -51.9F), P(382.5F, -40.9F), P(369.3F, -30.1F), P(-1.7F, -30.1F)};
                list->AddPolyline(ring, 6, ink, ImDrawFlags_Closed, Px(1.95F * s));
                for (const bool mirrored : {false, true}) {
                    const auto q = [&](float u, float v) { return P(mirrored ? 367.55F - u : u, v); };
                    const ImVec2 chevron[]{q(-9.3F, -50.8F), q(-22.2F, -40.85F), q(-9.3F, -30.9F)};
                    list->AddPolyline(chevron, 3, ink, ImDrawFlags_None, Px(2.6F * s));
                    const ImVec2 bracket[]{q(-4.3F, -47.1F), q(-1.8F, -45.2F), q(-1.8F, -36.5F), q(-4.3F, -34.5F)};
                    list->AddPolyline(bracket, 4, ink, ImDrawFlags_None, Px(2 * s));
                    list->AddTriangleFilled(q(-5.65F, -43.5F), q(-9.1F, -40.95F), q(-5.65F, -38.3F), ink);
                }
            }
        };

        void Bar(float x, float y, float width, float fill, const Gloss& gloss, float alpha, bool right = false, float flash = 0,
                 float height = 19.75F) {
            const MeterFrame frame(x, y, width, height);
            frame.Backing(alpha);
            const auto box = frame.Fill();
            const float amount = box.w * std::clamp(fill, 0.0F, 1.0F);
            GlossFill(box, right ? box.x + box.w - amount : box.x, right ? box.x + box.w : box.x + amount, gloss, alpha);
            frame.Trim(Fade(kSilver, alpha));
            if (flash > 0) frame.Trim(Fade(Mix(gloss.mid, IM_COL32_WHITE, 0.35F), alpha * flash));
        }

        void Engraved(float x, float y, float width, float fill, ImU32 ink, float height = 19.75F, bool right = false) {
            const ImU32 solid = ink | IM_COL32_A_MASK, dark = Mix(solid, kit::Black, 0.4F);
            Bar(x, y, width, fill, {dark, solid, dark}, static_cast<float>(ink >> IM_COL32_A_SHIFT) / 255, right, 0, height);
        }

        // A need's icon and its bar, engraved as the feral meter is, centred on y.
        void NeedBar(std::string_view key, float value, float x, float y, ImU32 ink) {
            if (value < 0) return;
            Icon(key, x, y, 20, ink);
            const bars::Mirror mirror;
            Engraved(x + 13, y - 5, 62, value, ink, 10);
        }

        // The fo4_ / fo76_ map symbols (fo4_<Stem>, see MapSymbol) use Skyrim's map art; other keys go through the skyrim
        // icon column.
        std::string_view SkyrimMarkerArt(std::string_view key) {
            if (!key.starts_with("fo4_") && !key.starts_with("fo76_")) return key;
            auto stem = key.substr(key.find('_') + 1);
            if (stem.ends_with(".outline")) stem.remove_suffix(8);
            static constexpr std::pair<std::string_view, std::string_view> kArt[]{
                {"Cave", "skyrim.map.cave"}, {"City", "skyrim.map.city_spires"}, {"DiamondCity", "skyrim.map.city_spires"},
                {"GoodNeighbor", "skyrim.map.city_spires"}, {"Encampment", "skyrim.map.hide_tent"}, {"Camper", "skyrim.map.teepee"},
                {"Industrial", "skyrim.map.waterwheel"}, {"IndustrialDome", "skyrim.map.waterwheel"}, {"IndustrialStacks", "skyrim.map.waterwheel"},
                {"BottlingPlant", "skyrim.map.waterwheel"}, {"GovtBuilding", "skyrim.map.palace"}, {"CustomHouse", "skyrim.map.palace"},
                {"FaneuilHall", "skyrim.map.palace"}, {"Metro", "skyrim.map.cave_maw"}, {"Sewer", "skyrim.map.cave_maw"},
                {"MilitaryBase", "skyrim.map.swords_shield"}, {"Airfield", "skyrim.map.swords_shield"}, {"Landmark", "skyrim.map.rock_pillar"},
                {"POI", "skyrim.map.rock_pillar"}, {"Office", "skyrim.map.tower_house"}, {"Lowrise", "skyrim.map.tower_house"},
                {"Skyscraper", "skyrim.map.tower"}, {"RadioTower", "skyrim.map.tower"}, {"Satellite", "skyrim.map.tower"},
                {"Observatory", "skyrim.map.tower"}, {"RuinsTown", "skyrim.map.arch_door"}, {"RuinsUrban", "skyrim.map.keep"},
                {"Sanctuary", "skyrim.map.house"}, {"Settlement", "skyrim.map.house"}, {"Town", "skyrim.map.house"},
                {"Brownstone", "skyrim.map.house"}, {"VassalSettlement", "skyrim.map.house"}, {"PotentialVassalSettlement", "skyrim.map.house"},
                {"RaiderSettlement", "skyrim.map.tusks"}, {"Vault", "skyrim.map.keyhole"}, {"Bunker", "skyrim.map.keyhole"},
                {"Farm", "skyrim.map.wheat"}, {"Forest", "skyrim.map.fir_tree"}, {"Graveyard", "skyrim.map.coffin"},
                {"Church", "skyrim.map.helm_hall"}, {"Castle", "skyrim.map.castle"}, {"Pier", "skyrim.map.longship"},
                {"Shipwreck", "skyrim.map.longship"}, {"USSConstitution", "skyrim.map.longship"}, {"Submarine", "skyrim.map.longship"},
                {"PondOrLake", "skyrim.map.anchor"}, {"SwanPond", "skyrim.map.anchor"}, {"Quarry", "skyrim.map.pickaxes"},
                {"Junkyard", "skyrim.map.mine_cart"}, {"FillingStation", "skyrim.map.forge"}, {"Hospital", "skyrim.map.pavilion"},
                {"School", "skyrim.map.banner_tower"}, {"PoliceStation", "skyrim.map.pennant_shield"}, {"Minutemen", "skyrim.map.star_shield"},
                {"BOS", "skyrim.map.rune_shield"}, {"Prydwen", "skyrim.map.rune_shield"}, {"Institute", "skyrim.map.dome_camp"},
                {"RadioactiveArea", "skyrim.map.mushroom"}, {"Door", "skyrim.map.arch_door"}, {"Quest", "compass.quest"},
                {"QuestMultiple", "compass.quest"}, {"QuestDoor", "compass.quest.door"}, {"PlayerSet", "skyrim.compass.quest_active"},
                {"PlayerLocation", "compass.player"}, {"PowerArmor", "compass.powerarmor"}, {"Dogmeat", "compass.pet"},
                {"Teammate", "compass.teammate"}};
            for (const auto& [from, art] : kArt)
                if (from == stem) return art;
            return "compass.location";
        }
    }

    void HealthGroup(const Health& health, const Palette& colors, float alpha, const Fades& fades) {
        const auto palette = HealthPalette(colors, health);

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Health);
        Anchor(Edge::Center);
        const float rads = std::clamp(health.rads, 0.0F, 1.0F);
        const auto pose = Motion(0, std::clamp(health.hp, 0.0F, 1 - rads), rads, health.flashOpacity.has_value());
        const float shown = alpha * fades.hp * (fades.native ? pose.alpha : 1.0F);
        const auto ink = Fade(palette.hud, shown);
        const MeterFrame frame(498.3F, 619.75F, 285.3F, 19.75F);
        frame.Backing(shown);
        const auto box = frame.Fill();
        const auto role = LowHealth(health) ? uicolors::Role::Warning : uicolors::Role::Health;
        const auto fill = core::hud::styles::CenteredHealthFill(box.x, box.w, pose.fill, rads);
        if (const float healed = health.Healed(); healed > pose.fill) {
            const auto coming = core::hud::styles::CenteredHealthFill(box.x, box.w, healed, rads);
            GlossFill(box, coming.start, coming.start + coming.width, Picked(role, kHealing), shown * 0.85F);
        }
        GlossFill(box, fill.start, fill.start + fill.width, Picked(role, kHealth), shown);
        if (rads > 0) GlossFill(box, box.x + box.w * (1 - rads), box.x + box.w, Picked(uicolors::Role::Rads, kPenalty), shown * health.radsFlashOpacity.value_or(1));
        frame.Trim(Fade(kSilver, shown));
        if (pose.flash > 0) frame.Trim(Fade(Mix(Picked(role, kHealth).mid, IM_COL32_WHITE, 0.35F), shown * pose.flash));
        Text(640, 646, 15, health.value, ink, Align::Center);
        // Under the value, in the group's alpha: the health meter fades out while full.
        const float below = health.vehicle >= 0 ? 14.0F : 0.0F;
        if (health.vehicle >= 0) {
            const MeterFrame vehicle(568, 664, 144, 11);
            vehicle.Backing(alpha);
            const auto track = vehicle.Fill();
            GlossFill(track, track.x, track.x + track.w * health.vehicle, kCondition, alpha);
            vehicle.Trim(Fade(kSilver, alpha));
            Vehicle(554, 669.5F, 15, Fade(colors.hud, alpha), VehicleArt::Horse);
        }
        if (health.glow > 0) {
            const auto glow = Fade(IM_COL32(142, 229, 57, 255), shown);
            const float end = fill.start + std::min(health.glow * box.w, fill.width);
            kit::Canvas()->PushClipRect(At(fill.start, box.y), At(end, box.y + box.h), true);
            for (float x = fill.start - 8; x < end; x += 8) Line(x, box.y + box.h, x + 6, box.y, glow, 2);
            kit::Canvas()->PopClipRect();
        }
        fusionui::fo4::hud::Part radiationPart(fusionui::fo4::hud::LayoutId::Radiation);
        Anchor(Edge::Center);
        const auto radiation = Fade(RadsInk(palette), alpha * fades.rads);
        if (health.radiation) Icon("hud.rads", 806, 630, 20, radiation);
        DotRow(health.dots, health.radiation ? 820 : 798, 630, 18, 22, ink);
        if (health.radsGained > 0) Text(640, 670 + below, 14, std::vformat(fusionhud::i18n::Text("$FusionHUD_RadsGained", "+{} RADS"), std::make_format_args(health.radsGained)), radiation, Align::Center);
    }

    void RightGroup(const Right& right, const Palette& palette, float alpha, const Fades& fades) {
        const fusionui::styles::ConditionPresentation display(right, true, true);

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Weapon);
        const auto ink = [&](float fade) { return Fade(palette.hud, alpha * fade); };
        const auto meter = [&](float fade, float own) { return alpha * fade * (fades.native ? own : 1.0F); };
        Anchor(Edge::Right);
        {
            fusionui::fo4::hud::Part apPart(fusionui::fo4::hud::LayoutId::Ap);
            const float fatigue = std::clamp(right.fatigue, 0.0F, 1.0F);
            const auto ap = Motion(1, ApAfterQueue(right), fatigue, right.flashOpacity.has_value());
            const auto stamina = Picked(uicolors::Role::Ap, kStamina);
            const bars::Mirror mirror(bars::g_reverse, At(873.75F + 285.77F / 2, 617.34F).x);
            Bar(873.75F, 617.34F, 285.77F, ap.fill, stamina, meter(fades.ap, ap.alpha), true, ap.flash);
            if (fatigue > 0) {
                const auto box = MeterFrame(873.75F, 617.34F, 285.77F, 19.75F).Fill();
                GlossFill(box, box.x, box.x + box.w * fatigue, Picked(uicolors::Role::Rads, kPenalty), meter(fades.ap, ap.alpha));
            }
            if (!right.apCosts.empty()) {
                const auto box = MeterFrame(873.75F, 617.34F, 285.77F, 19.75F).Fill();
                const float spent = std::clamp(right.ap, 0.0F, 1.0F);
                GlossFill(box, box.x + box.w * (1 - spent), box.x + box.w * (1 - ap.fill), stamina, meter(fades.ap, ap.alpha) * 0.4F);
            }
        }
        if (right.ammo) {
            const auto line = screens::hud::AmmoLine(right, 1, " / ", " | ");
            Text(1209, 657, 16, line, ink(fades.ammo), Align::Right, true, 0, 1);
            float nameEnd = 1209 - TextWidth(16, line, true, 1) - 8;
            if (!right.equippedArt.empty()) {
                fusionhud::weaponlayout::Part picture(fusionhud::weaponlayout::Slot::Picture);
                const float x1 = nameEnd;
                nameEnd = screens::hud::ArtEndingAt(right.equippedArt, x1 - 110, 652, x1, 678);
                ConditionArt(right.equippedArt, 1, nameEnd, 652, x1, 678, ink(fades.ammo));
                nameEnd -= 8;
            }
            Text(nameEnd, 659, 13, right.ammoName, ink(fades.ammo), Align::Right, false, 200);
        }
        if (right.explosives >= 0) {
            fusionui::fo4::hud::Part grenades(fusionui::fo4::hud::LayoutId::Grenades);
            ExplosiveIcon(right, 1181, 600, 21, ink(fades.explosives));
            Text(1209, 590, 17, std::to_string(right.explosives), ink(fades.explosives), Align::Right);
            Text(1164, 593, 13, right.explosiveName, ink(fades.explosives), Align::Right, false, 200);
        }
        if (right.overheat >= 0) {
            Icon("hud.overheat", 1181, 567, 20, ink(fades.overheat));
            Engraved(874, 564, 285.77F, right.overheat, ink(fades.overheat), 11);
        }
        // The condition meter sits in the left column with the effects, far from the ammo, so it moves with them.
        fusionui::fo4::hud::Part effectsPart(fusionui::fo4::hud::LayoutId::Effects);
        Anchor(Edge::Left);
        const float lift = core::hud::styles::MagickaDrawn() ? 48.0F : 0.0F;
        if (right.condition >= 0) {
            fusionhud::weaponlayout::Part conditionPart(fusionhud::weaponlayout::Slot::Condition, fusionui::fo4::hud::Edge::Left);
            const auto spans = screens::hud::ConditionSpans(right, 121.3F, 407.07F, 10);
            for (const auto& span : spans) {
                const auto condition = screens::hud::ConditionMeter(span.condition);
                const bars::Mirror mirror(bars::WeaponReversed(false) && !span.art, At((span.x0 + span.x1) / 2, 617.49F - lift).x);
                const auto charge = Motion(&span == &spans.back() ? 2 : 4, span.condition);
                // The art stops above the CND caption; Skyrim's long bar is wider than a weapon of this height.
                if (span.art) {
                    ConditionArt(*span.art, span.condition, span.x0, 604 - lift, span.x1, 643 - lift, ink(fades.condition));
                } else if (span.threshold > 0 && !condition.overRepaired) {
                    const MeterFrame frame(span.x0, 617.49F - lift, span.x1 - span.x0, 19.75F);
                    const auto a = meter(fades.condition, charge.alpha);
                    frame.Backing(a);
                    const auto box = frame.Fill();
                    fusionui::styles::ConditionFill(kit::Canvas(), At(box.x, box.y), At(box.x + box.w, box.y + box.h),
                                                   charge.fill, span.threshold, Fade(kCondition.mid, a), 0);
                    frame.Trim(Fade(kSilver, a));
                } else {
                    Bar(span.x0, 617.49F - lift, span.x1 - span.x0, charge.fill, condition.overRepaired ? kOverRepaired : kCondition,
                        meter(fades.condition, charge.alpha), false, condition.overRepaired ? 1.0F : 0.0F);
                }
            }
            if (display.icon) Weapon(right, 103, 627 - lift, 25, ink(fades.condition));
            const bool paired = !display.percent.empty() || display.swap;
            if (display.text) Text(paired ? (display.swap ? 407.0F : 121.0F) : 264.0F, 644 - lift, 14, fusionhud::i18n::Text("$ItemInfo_CND", "CND"),
                                   ink(fades.condition), paired ? (display.swap ? Align::Right : Align::Left) : Align::Center);
            if (!display.percent.empty()) Text(display.swap ? 121.0F : 407.0F, 644 - lift, 14, display.percent, ink(fades.condition), display.swap ? Align::Left : Align::Right);
        }
        for (std::size_t i = 0; i < right.effects.size(); ++i) {
            const auto& effect = right.effects[i];
            const float x = 137 + static_cast<float>(i % 10) * 29;
            const float y = 585 - lift - static_cast<float>(i / 10) * 30;
            const auto color = Fade(effect.negative ? WarningInk(palette) : palette.hud, alpha * fades.effects);
            Icon(effect.icon, x, y, 22, color);
            if (effect.remaining >= 0) Meter(x - 10, y + 13, 20, 2, effect.remaining, color);
            if (effect.count > 1) Text(x + 9, y + 2, 12, std::to_string(effect.count), color);
        }
        fusionui::fo4::hud::Part needsPart(fusionui::fo4::hud::LayoutId::Needs);
        Anchor(Edge::Left);
        const auto strained = [&](float value) { return Fade(StrainInk(NeedStrain(value), palette), alpha * fades.needs); };
        NeedBar("hud.hunger", right.hunger, 137, 677, strained(right.hunger));
        NeedBar("hud.thirst", right.thirst, 229, 677, strained(right.thirst));
        NeedBar("effect.sleep", SleepFill(right.sleep), right.feral >= 0 ? 413.0F : 321.0F, 677,
                Fade(StrainInk(SleepStrain(right.sleep), palette), alpha * fades.needs));
        NeedBar("hud.hygiene", right.hygiene, right.feral >= 0 ? 505.0F : 413.0F, 677, ink(fades.needs));
        // A row of their own under the needs: further along this one they run under the health bar's rads popup.
        {
            fusionui::fo4::hud::Part readoutsPart(fusionui::fo4::hud::LayoutId::Readouts);
            // In the needs bars' columns.
            Readouts(right.readouts, 137 - 8.4F, 699, 14, ink(fades.needs), false, true, 92);
        }
        if (right.feral >= 0) {
            Text(133, 663, 14, fusionhud::i18n::Text("$FusionHUD_Feral", "FERAL"), ink(fades.needs));
            const bars::Mirror mirror;
            Engraved(193, 671, 202, right.feral, ink(fades.needs), 10);
        }
    }

    void CompassGroup(const Compass& compass, const Palette& palette, float alpha, bool insideArea, bool, float areaAge) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Compass);
        Anchor(Edge::Center);
        const auto ink = Fade(palette.hud, alpha);
        if (!compass.dial) {
            // CompassFrame (shape 467, 60% opaque).
            constexpr float cx = 640.1F, cy = 71.8F;
            const ImVec2 plate[]{At(cx - 181.4F, cy), At(cx - 164.65F, cy - 13.2F), At(cx + 164.6F, cy - 13.2F), At(cx + 181.35F, cy),
                                 At(cx + 164.6F, cy + 13.15F), At(cx - 164.65F, cy + 13.15F)};
            kit::Canvas()->AddConvexPolyFilled(plate, 6, Fade(IM_COL32(1, 1, 1, 255), alpha * 0.6F));
            const auto rule = Fade(IM_COL32(153, 153, 153, 255), alpha * 0.6F);
            Line(cx - 158, cy - 9.75F, cx + 158, cy - 9.75F, rule, 1.8F);
            Line(cx - 158, cy + 9.6F, cx + 158, cy + 9.6F, rule, 1.8F);
            for (const bool left : {false, true})
                icons::Draw(kit::Canvas(), "skyrim.hud.compass_knot", At(left ? cx - 163.75F : cx + 163.75F, cy), Px(35.5F), rule, 1, false, 0, left);
            static constexpr const char* letters[]{"N", "E", "S", "W"};
            for (int i = 0; i < 4; ++i) {
                const float delta = std::fmod(static_cast<float>(i) * 90.0F - compass.heading + 540.0F, 360.0F) - 180.0F;
                if (std::abs(delta) <= kCompassHalfView) Text(639.35F + delta / kCompassHalfView * 162, 61, 17, letters[i], ink, Align::Center);
            }
        }
        const auto foot = [&](float position) -> ImVec2 {
            if (compass.dial) return fusionhud::helmetdial::Foot(*compass.dial, position, At, {640, 360});
            return {639.35F + std::clamp(position, -1.0F, 1.0F) * 162, 72};
        };
        for (const auto& marker : compass.markers) {
            auto art = SkyrimMarkerArt(marker.icon);
            if (const auto mapped = fusionui::icons::GameKey("skyrim", art); !mapped.empty()) art = mapped;
            const auto mark = CompassMarkKey(marker);
            if (!mark.empty()) art = mark;
            // Skyrim's quest and location art is a light body inside a black edge (the .back layer); an undiscovered
            // place swaps the two. Art without that layer is dimmed instead.
            const std::string back = std::string(art) + ".back";
            const bool layered = icons::HasArt(back);
            const float dim = layered ? 1.0F : art != marker.icon && marker.undiscovered ? 0.45F : UndiscoveredAlpha(marker);
            const auto color = Fade(CompassInk(marker, palette), alpha * marker.alpha * dim);
            // hudmenu.swf's marker scales: enemy dots 28.2 x 0.305, quest art 42 x 0.8 and location art 40.65 x 0.8, so the
            // quest and location markers stand taller than the compass plate, as in Skyrim.
            constexpr auto style = fusionhud::hudrules::CompassStyle::kSkyrim;
            const float size = !mark.empty() && marker.pet ? 24.0F
                               : marker.icon.starts_with("compass.enemy") ? fusionhud::hudrules::CompassSizes(style).enemy
                               : marker.isLocation                      ? 32.5F * marker.scale
                               : marker.frame == "Corpse"               ? fusionhud::hudrules::CompassSizes(style).icon * fusionhud::hudrules::CorpseMarkerScale(style)
                                                                        : fusionhud::hudrules::CompassSizes(style).icon;
            const auto [x, line] = foot(marker.position);
            const float y = compass.dial ? line - std::max(size / 2, 13.0F) : line;
            if (layered) {
                const auto edge = Fade(kit::Black, alpha * marker.alpha);
                icons::Draw(kit::Canvas(), back, At(x, y), Px(size), marker.undiscovered ? color : edge);
                icons::Draw(kit::Canvas(), art, At(x, y), Px(size), marker.undiscovered ? edge : color);
            } else if (art.starts_with("skyrim.") || marker.frame == "Provider") {
                icons::Draw(kit::Canvas(), art, At(x, y), Px(size), color);
            } else {
                Icon(art, x, y, size, color);
            }
            if (!marker.isLocation) HeightArrow(kit::Canvas(), At, x, y - size / 2, y + size / 2, marker.height, 2.5F, color);
        }
        const auto x = [&](const CompassMarker& marker) { return foot(marker.position).x; };
        const auto width = [](const CompassMarker& marker, const std::string& text) {
            return TextWidth(12, text) + CompassArrowWidth(marker, 12) + marker.titleStars * 13.0F;
        };
        CompassTexts(compass.markers, x, width, [&](const CompassMarker& marker, const std::string& text, int row) {
            const float undiscovered = SkyrimMarkerArt(marker.icon) != marker.icon && marker.undiscovered ? 0.45F : UndiscoveredAlpha(marker);
            const auto color = Fade(CompassInk(marker, palette), alpha * marker.alpha * undiscovered);
            const float y = foot(marker.position).y - (compass.dial ? 51.0F : 35.0F) - static_cast<float>(row) * 14, left = x(marker) - width(marker, text) / 2;
            Text(left, y, 12, text, color);
            const float after = left + TextWidth(12, text);
            CompassArrow(kit::Canvas(), At, after, y + 7, 12, marker.arrow, compass.chevrons, color);
            for (int i = 0; i < marker.titleStars; ++i)
                Icon("legendary.star", after + CompassArrowWidth(marker, 12) + 7 + static_cast<float>(i) * 13, y + 7, 12, color);
        });
        const ImVec2 caption = compass.dial ? foot(0) : ImVec2{640, -5};
        Text(caption.x, caption.y + 19, 14, fusionhud::i18n::Text("$FusionHUD_InsideObjectiveArea", "INSIDE OBJECTIVE AREA"), Fade(ink, AreaCaptionAlpha(insideArea, areaAge)), Align::Center);
    }

    void QuestTracker(const std::vector<Quest>& quests, const Palette& palette, float alpha) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Quests);
        Anchor(Edge::Left);
        const auto [ink, objectiveInk] = core::hud::styles::QuestTrackerInk(palette.hud, alpha);
        float y = BelowClock(false, 98);
        for (const auto& quest : quests) {
            if (quest.event) Icon("hud.quest", 57, y + 15.5F, 18, ink);
            else QuestMark(quest, 57, y + 15.5F, 24, ink);
            y = Wrapped(76, y, 21, 315, quest.title, ink, true, Align::Left);
            y = QuestTimer(76, y, 16, 315, quest.timer, objectiveInk, WarningInk(palette), Align::Left);
            for (const auto& objective : quest.objectives) y = ObjectiveRow(76, y, 17, 315, objective, objectiveInk, WarningInk(palette), Align::Left);
            if (quest.event) Line(76, y + 3, 391, y + 3, Fade(ink, 0.45F));
            y += 19;
        }
        // The messages start under the tracker (230 fits one quest): a longer list ran them over it.
        if (alpha > 0 && !quests.empty()) ReserveNotice(y);
    }

    void StealthBrackets(const Stealth& stealth, const Palette& palette, float alpha) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Stealth);
        Anchor(Edge::Center);
        // Skyrim's sneak eye (SneakAnimInstance); it has no caption. Half open is where hidden becomes detected, and
        // danger cools to caution.
        const bool seen = stealth.level == StealthLevel::Detected || stealth.level == StealthLevel::Danger;
        const float open = (stealth.Exposure() + (seen ? 1 : 0)) / 2;
        // The nearest of the three drawings, its height (a share of its square) stretched to the opening.
        struct Pose { const char* art; float height; };
        static constexpr Pose poses[]{{"skyrim.hud.sneak_eye_closed", 0.11F}, {"skyrim.hud.sneak_eye_half", 0.26F},
                                      {"skyrim.hud.sneak_eye_open", 0.42F}};
        const auto& pose = poses[open < 0.25F ? 0 : open < 0.75F ? 1 : 2];
        const float stretch = (poses[0].height + (poses[2].height - poses[0].height) * open) / pose.height;
        constexpr float kHalf = 65.2F / 2;
        const auto from = At(639.8F - kHalf, 359.8F - kHalf * stretch), to = At(639.8F + kHalf, 359.8F + kHalf * stretch);
        icons::DrawRect(kit::Canvas(), std::string(pose.art) + ".back", from, to, Fade(kit::Black, alpha * 0.6F));
        icons::DrawRect(kit::Canvas(), pose.art, from, to, Fade(StealthInk(stealth, palette), alpha));
    }

    void EnemyGroup(const Enemy& enemy, const Palette& palette, float alpha) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Enemy);
        // A row under the name; the details under it step down for it.
        const float below = enemy.vehicle >= 0 ? 12.0F : 0.0F;
        if (alpha > 0)
            ReserveNotice((enemy.healthText.empty() ? 129.0F : enemy.resistances.empty() ? 151.0F : 178.0F) + (enemy.weapon.empty() ? 0.0F : 20.0F) + below,
                          NoticeGroup::Center);
        Anchor(Edge::Center);
        const auto ink = Fade(enemy.color ? enemy.color : palette.hud, alpha);
        // EnemyHealth_mc: shapes 798/800/803.
        auto* list = kit::Canvas();
        const ImVec2 plate[]{At(510.9F, 85.1F), At(769.8F, 85.1F), At(752.9F, 98.3F), At(528.0F, 98.3F)};
        list->AddConvexPolyFilled(plate, 4, Fade(kit::Black, alpha * 0.6F));
        const ImVec2 ring[]{At(517.3F, 87.8F), At(762.4F, 87.8F), At(751.7F, 95.55F), At(528.1F, 95.55F)};
        list->AddPolyline(ring, 4, Fade(kSilver, alpha), ImDrawFlags_Closed, Px(1.6F));
        const ImVec2 slot[]{At(522.7F, 89.6F), At(756.7F, 89.6F), At(750.8F, 93.7F), At(528.6F, 93.7F)};
        list->AddConvexPolyFilled(slot, 4, Fade(IM_COL32(54, 14, 14, 255), alpha * 0.47F));
        const float half = 116.7F * std::clamp(enemy.health, 0.0F, 1.0F);
        const Box bar{525.6F, 89.6F, 228.2F, 4.1F};
        if (enemy.preview >= 0) {
            // The bar closes in from both ends, so the shots' share is lost at both.
            const float kept = 116.7F * enemy.preview, blink = alpha * DamagePreviewBlink(ImGui::GetTime());
            GlossFill(bar, 640.2F - kept, 640.2F + kept, EnemyGloss(), alpha);
            GlossFill(bar, 640.2F - half, 640.2F - kept, EnemyGloss(), blink);
            GlossFill(bar, 640.2F + kept, 640.2F + half, EnemyGloss(), blink);
        } else GlossFill(bar, 640.2F - half, 640.2F + half, EnemyGloss(), alpha);
        DotRow(enemy.dots, 776, 92, 15, 19, ink);

        constexpr float nameFit = 150;
        Text(640, 99, 17, enemy.name, ink, Align::Center, true, nameFit);
        const float knot = std::min(TextWidth(17, enemy.name), nameFit) / 2 + 4;
        const auto rules = Fade(IM_COL32(166, 168, 171, 255), alpha * 0.6F);
        for (const float side : {-1.0F, 1.0F}) {
            const float outer = 640 + side * (knot + 19.8F), end = 640 + side * 97.5F, tip = 640 + side * 108;
            if (side * (end - outer) > 0) {
                const ImVec2 band[]{At(outer, 104.7F), At(tip, 104.7F), At(end + side * 1.9F, 113), At(outer, 113)};
                list->AddConvexPolyFilled(band, 4, Fade(kit::Black, alpha * 0.6F));
                Line(outer, 107.45F, end + side * 6, 107.45F, rules, 1.3F);
                Line(outer, 110.3F, end + side * 3, 110.3F, rules, 1.3F);
            }
            const auto at = At(640 + side * (knot + 9.9F), 108.8F);
            icons::Draw(list, "skyrim.hud.name_knot.back", at, Px(23.5F * 0.84F), Fade(kit::Black, alpha * 0.6F), 1, false, 0, side < 0);
            icons::Draw(list, "skyrim.hud.name_knot", at, Px(23.5F * 0.84F), rules, 1, false, 0, side < 0);
        }

        if (enemy.vehicle >= 0) {
            const MeterFrame vehicle(580, 119, 120, 9);
            vehicle.Backing(alpha);
            const auto fill = vehicle.Fill();
            GlossFill(fill, fill.x, fill.x + fill.w * enemy.vehicle, kCondition, alpha);
            vehicle.Trim(Fade(kSilver, alpha));
            Vehicle(569, 123.5F, 13, ink, VehicleArt::Horse);
        }
        if (enemy.level >= 0) Text(527, 100, 15, std::to_string(enemy.level), ink, Align::Right);
        if (enemy.skull) Icon(enemy.skullIcon, 500, 108.8F, 17, ink);
        const int stars = enemy.stars > 0 ? enemy.stars : enemy.legendary ? 1 : 0;
        for (int i = 0; i < stars; ++i) Icon("legendary.star", 760 + static_cast<float>(i) * 17, 108.8F, 15, ink);
        if (enemy.boss) Icon("hud.team.leader", 760 + static_cast<float>(stars) * 17 + 2, 108.8F, 17, ink);
        if (!enemy.healthText.empty()) {
            Text(640, 122 + below, 14, enemy.healthText, ink, Align::Center);
            float total = -12;
            for (const auto& resistance : enemy.resistances) total += 15 + 2 + TextWidth(13, std::to_string(resistance.value)) + 12;
            float x = 640 - total / 2;
            for (const auto& resistance : enemy.resistances) {
                const auto value = std::to_string(resistance.value);
                Icon(resistance.icon, x + 7.5F, 155 + below, 15, ink);
                Text(x + 17, 146 + below, 13, value, ink);
                x += 15 + 2 + TextWidth(13, value) + 12;
            }
        }
        if (!enemy.weapon.empty()) Text(640, (enemy.resistances.empty() ? 142.0F : 168.0F) + below, 13, enemy.weapon, ink, Align::Center, false, 240);
    }

    void CritMeter(const Crit& crit, const Palette& palette, float alpha) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Crit);
        Anchor(Edge::Center);
        const auto ink = Fade(palette.hud, alpha);
        Text(640, 546, 16, fusionhud::i18n::Text("$FusionHUD_CriticalCaps", "CRITICAL"), ink, Align::Center);
        Engraved(540, 571, 200, crit.fill, Fade(ink, crit.flashOpacity.value_or(1)), 11);
        for (int i = 0; i < crit.maxBanks; ++i)
            Icon(i < crit.banks ? "legendary.star" : "legendary.star.empty", 620 + static_cast<float>(i) * 20, 599, 14, ink);
    }

    void EncounterBar(const Encounter& encounter, const Palette& palette, float alpha) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Encounter);
        Anchor(Edge::Center);
        const auto ink = Fade(EnemyInk(palette), alpha);
        const float top = NoticeTop(258, NoticeGroup::Center);
        Icon(encounter.icon, 429, top + 34.5F, 24, ink);
        Text(640, top, 21, encounter.name, ink, Align::Center, true, 380);
        Engraved(450, top + 27, 380, encounter.health, ink, 15);
        if (alpha > 0) ReserveNotice(top + 39, NoticeGroup::Center);
    }

    void ExperienceMeter(const Experience& xp, const Palette& palette, float alpha) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Experience);
        // Skyrim has no XP readout: a gain plays as its skill-increase notice (QuestUpdateBase > LevelMeterBase), the
        // animated message over "Level Progress" with the level beside the bar, which fills once the meter is in.
        if (alpha > 0) ReserveNotice(xp.hint.empty() ? 240.0F : 262.0F, NoticeGroup::Center);
        Anchor(Edge::Center);
        constexpr float kFrame = 1.0F / 24, kIn = 17 * kFrame, kFill = 1.44F;
        const bool settled = xp.age < 0;
        const float age = settled ? 1e3F : xp.age;
        const float life = xp.levelUp ? kSkyrimLevelUpSeconds : kSkyrimExperienceSeconds;
        const float meter = settled ? 1 : std::clamp(std::min(age / kIn, (life - age) / (16 * kFrame)), 0.0F, 1.0F);
        const float filled = std::clamp((age - kIn) / kFill, 0.0F, 1.0F);
        const bool leveled = xp.levelUp && filled >= 1;
        const auto ink = Fade(palette.hud, alpha * meter);
        Text(555, 214, 16, fusionhud::i18n::Text("$FusionHUD_LevelProgress", "Level Progress"), Fade(palette.hud, alpha * meter * 0.6F), Align::Right, false);
        const float target = xp.levelUp ? 1.0F : xp.to;
        Engraved(561, 212, 220, settled ? target : xp.from + (target - xp.from) * filled, ink, 22);
        Text(785, 211, 20, std::to_string(leveled || !xp.levelUp ? xp.level : xp.level - 1), ink);
        if (!xp.hint.empty()) PadText(640, 246, 16, xp.hint, ink, Align::Center, false);
        if (leveled && !settled && age - kIn - kFill < 28 * kFrame) {
            const float flash = 1 - (age - kIn - kFill) / (28 * kFrame);
            hudDraw::Box(561, 206, 220, 34, Fade(IM_COL32(200, 225, 255, 255), alpha * flash * 0.45F));
        }
        // AnimatedLetter: each letter fades in over 15 frames a frame after the last, holds, and is out by frame 65.
        const std::string message = leveled ? fusionhud::i18n::Text("$LEVEL UP", "LEVEL UP") : std::vformat(fusionhud::i18n::Text("$FusionHUD_ExperienceGained", "+{} EXPERIENCE"), std::make_format_args(xp.gained));
        const float start = leveled ? kIn + kFill : 0;
        float x = 640 - TextWidth(30, message) / 2;
        int index = 0;
        for (std::size_t i = 0; i < message.size(); ++index) {
            std::size_t next = i + 1;
            while (next < message.size() && (static_cast<unsigned char>(message[next]) & 0xC0) == 0x80) ++next;
            const auto letter = std::string_view{message}.substr(i, next - i);
            const float local = settled ? 30 * kFrame : age - start - static_cast<float>(index) * kFrame;
            const float shown = std::clamp(std::min(local / (15 * kFrame), (65 * kFrame - local) / (14 * kFrame)), 0.0F, 1.0F);
            Text(x, 152, 30, letter, Fade(palette.hud, alpha * shown));
            x += TextWidth(30, letter);
            i = next;
        }
    }

    void HoldPrompt(const Hold& hold, const Palette& palette, float alpha) {

        fusionhud::weaponlayout::PromptPart part(hold.progress >= 0);
        Anchor(Edge::Center);
        const auto ink = Fade(palette.hud, alpha);
        Text(640, 409, 20, hold.title, ink, Align::Center, true, 390);
        RolloverHintRow(hold, 640, 438, 20, ink, 390);
        if (hold.progress >= 0) Engraved(536, 471, 208, hold.progress, ink, 11);
    }

    void CrosshairGroup(const Crosshair& crosshair, const Palette& palette, float alpha) {
        // Skyrim keeps its NoTarget crosshair with the weapon sheathed (Dot, which never spreads); Target is its activate
        // look, Favor its follower-command one.
        ReticleArt(crosshair, palette, alpha, 40.1F, "skyrim.crosshair.standard", "skyrim.crosshair.standard",
                   "skyrim.crosshair.target", "skyrim.crosshair.favor");
    }

    void MagickaBar(const Magicka& magicka, const Palette& palette, float alpha, bool native) {
        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Magicka);
        core::hud::styles::MarkMagicka();
        Anchor(Edge::Left);
        const auto pose = Motion(3, magicka.warning ? std::min(magicka.fill, 0.999F) : magicka.fill, 0, magicka.flashOpacity.has_value());
        const float shown = alpha * (native ? pose.alpha : 1.0F);
        const auto gloss = magicka.color ? Gloss{Mix(*magicka.color | IM_COL32_A_MASK, kit::Black, 0.5F), *magicka.color | IM_COL32_A_MASK,
                                                 Mix(*magicka.color | IM_COL32_A_MASK, kit::Black, 0.65F)}
                                         : kMagicka;
        const MeterFrame frame(121.3F, 617.49F, 285.77F, 19.75F);
        frame.Backing(shown);
        const auto box = frame.Fill();
        const float ink = static_cast<float>(MagickaInk(magicka, IM_COL32_WHITE) >> IM_COL32_A_SHIFT) / 255;
        GlossFill(box, box.x, box.x + box.w * std::clamp(pose.fill, 0.0F, 1.0F), gloss, shown * ink);
        frame.Trim(Fade(kSilver, shown));
        if (pose.flash > 0) frame.Trim(Fade(Mix(gloss.mid, IM_COL32_WHITE, 0.35F), shown * pose.flash));
        // Under the bar: with magicka shown the CND caption rises to 596, over it.
        if (!magicka.label.empty()) Text(264, 641, 14, magicka.label, Fade(palette.hud, shown), Align::Center);
    }

    void Draw(const Frame& frame, const Palette& palette) {
        const float alpha = frame.alpha;
        const auto& fades = frame.fades;
        if (frame.magicka && !frame.powerArmor) skyrim::MagickaBar(*frame.magicka, palette, alpha * fades.magicka, fades.native);
        if (!frame.powerArmor) skyrim::HealthGroup(frame.health, palette, alpha, fades);
        if (!frame.powerArmor) skyrim::RightGroup(frame.right, palette, alpha, fades);
        else if (const auto [right, armored] = PowerArmorEffects(frame.right, fades); !right.effects.empty()) skyrim::RightGroup(right, palette, alpha, armored);
        skyrim::CompassGroup(frame.compass, CompassPalette(frame.compass, palette), alpha * fades.compass, frame.insideArea, frame.powerArmor, frame.areaAge);
        skyrim::QuestTracker(frame.quests, palette, alpha * fades.quests);
        if (frame.enemy) skyrim::EnemyGroup(*frame.enemy, palette, alpha);
        if (frame.stealth) skyrim::StealthBrackets(*frame.stealth, palette, alpha * fades.stealth);
        if (frame.crit) skyrim::CritMeter(*frame.crit, palette, alpha);
        if (frame.xp) skyrim::ExperienceMeter(*frame.xp, palette, alpha * fades.xp);
        for (const auto& encounter : frame.encounters) skyrim::EncounterBar(encounter, palette, alpha);
        if (frame.hold) skyrim::HoldPrompt(*frame.hold, palette, alpha);
    }
}
