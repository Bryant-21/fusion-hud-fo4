#include "styles/fo76/HudOverlays.h"
#include "styles/common/Overlays.h"
#include "styles/fo76/Inventory.h"
#include "fusionui/fo76/Theme.h"
#include "core/HudAnim.h"
#include "core/OverlayStyles.h"
#include "styles/HudWidgets.h"
#include "styles/fo76/HudWidgets.h"
#include "hud/UiText.h"
#include "core/FusionCoreRules.h"
#include "styles/RecordBox.h"

#include <array>
#include <format>

namespace fusionui::fo76::hud {
    namespace {
        using namespace draw;
        using core::hud::EaseOut;
        using core::hud::Envelope;
        using fo4::hud::Anchor;
        using fo4::hud::Edge;

        constexpr float kPi = 3.14159265F;
        constexpr ImU32 kBlack = IM_COL32(0, 0, 0, 255);
        constexpr ImU32 kWhite = IM_COL32(255, 255, 255, 255);
        constexpr ImU32 kCream = IM_COL32(255, 255, 203, 255);
        constexpr ImU32 kGold = IM_COL32(245, 203, 91, 255);
        constexpr ImU32 kDark = IM_COL32(24, 28, 29, 255);
        constexpr ImU32 kSkin = IM_COL32(255, 225, 186, 255);

        // Flash text field placed by its top edge and font size: 2-unit gutter, then the ascender.
        void Field(float x, float top, float size, std::string_view text, ImU32 color, bool bold, Align align, Fx fx = {}) {
            PadCaps(x, top + 2.0F + kCapTopEm * size, size * kCapEm, text, color, bold, align, 0.0F, fx);
        }

        template <std::size_t N>
        void Poly(const std::array<ImVec2, N>& stage, float dx, ImU32 color) {
            std::array<ImVec2, N> px;
            for (std::size_t i = 0; i < N; ++i) px[i] = fo4::Stage(stage[i].x + dx, stage[i].y);
            fo4::Canvas()->AddConvexPolyFilled(px.data(), static_cast<int>(N), color);
        }
        template <std::size_t N>
        void Outline(const std::array<ImVec2, N>& stage, float dx, ImU32 color, float thickness) {
            std::array<ImVec2, N> px;
            for (std::size_t i = 0; i < N; ++i) px[i] = fo4::Stage(stage[i].x + dx, stage[i].y);
            fo4::Canvas()->AddPolyline(px.data(), static_cast<int>(N), color, ImDrawFlags_Closed, fo4::Px(thickness));
        }

        void Burst(float cx, float cy, float radius, int count, float turn, ImU32 color) {
            auto* list = fo4::Canvas();
            const auto centre = fo4::Stage(cx, cy);
            const auto clear = color & ~IM_COL32_A_MASK;
            const float half = kPi / static_cast<float>(count) * 0.5F;
            for (int i = 0; i < count; ++i) {
                const float a = turn + 2.0F * kPi * static_cast<float>(i) / static_cast<float>(count);
                const auto p = [&](float angle) { return fo4::Stage(cx + radius * std::cos(angle), cy + radius * std::sin(angle)); };
                list->PrimReserve(3, 3);
                const auto uv = ImGui::GetFontTexUvWhitePixel();
                const auto base = static_cast<ImDrawIdx>(list->_VtxCurrentIdx);
                list->PrimWriteVtx(centre, uv, color);
                list->PrimWriteVtx(p(a - half), uv, clear);
                list->PrimWriteVtx(p(a + half), uv, clear);
                list->PrimWriteIdx(base);
                list->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1));
                list->PrimWriteIdx(static_cast<ImDrawIdx>(base + 2));
            }
        }

        constexpr DropShadow kInkRim{kInk, 0.0F, 0.0F, 3.0F, 20.0F};

        // `turn` spins it clockwise.
        void RouletteWheel(float cx, float cy, float turn, float alpha) {
            auto* list = fo4::Canvas();
            const auto at = [&](float r, float angle) { return fo4::Stage(cx + r * std::cos(angle), cy + r * std::sin(angle)); };
            const auto centre = fo4::Stage(cx, cy);
            constexpr float kRim = 166.0F, kPockets = 158.0F, kRing = 107.0F, kHub = 94.0F, kCap = 133.0F;
            list->AddCircleFilled(centre, fo4::Px(kRim + 3), Fade(kInk, alpha), 96);
            list->AddCircleFilled(centre, fo4::Px(kRim), Fade(IM_COL32(205, 204, 202, 255), alpha), 96);
            constexpr int kCount = 12;
            constexpr float kStep = 2.0F * kPi / kCount;
            for (int i = 0; i < kCount; ++i) {
                const float a0 = turn - kPi / 2 - kStep / 2 + kStep * static_cast<float>(i);
                const ImU32 pocket = i == 0 ? IM_COL32(70, 128, 34, 255) : i % 2 ? IM_COL32(200, 34, 30, 255) : IM_COL32(28, 26, 23, 255);
                list->PathArcTo(centre, fo4::Px(kPockets), a0, a0 + kStep, 8);
                list->PathArcTo(centre, fo4::Px(kRing), a0 + kStep, a0, 8);
                list->PathFillConvex(Fade(pocket, alpha));
                const auto cap = at(kCap, a0 + kStep / 2);
                list->AddCircleFilled(cap, fo4::Px(19), Fade(IM_COL32(255, 252, 236, 255), alpha), 24);
                list->AddCircleFilled(cap, fo4::Px(16), Fade(IM_COL32(200, 6, 4, 255), alpha), 24);
                list->AddCircle(cap, fo4::Px(11), Fade(IM_COL32(255, 252, 236, 255), alpha * 0.8F), 24, fo4::Px(1.5F));
            }
            list->AddCircle(centre, fo4::Px(kPockets), Fade(kInk, alpha), 96, fo4::Px(2));
            list->AddCircleFilled(centre, fo4::Px(kRing), Fade(IM_COL32(23, 62, 34, 255), alpha), 96);
            list->AddCircleFilled(centre, fo4::Px(kHub), Fade(IM_COL32(28, 26, 23, 255), alpha), 96);
        }

        constexpr ImU32 kTierPlates[] = {IM_COL32(203, 72, 50, 255),  IM_COL32(246, 114, 89, 255),  IM_COL32(110, 135, 154, 255),
                                         IM_COL32(77, 143, 191, 255), IM_COL32(89, 169, 211, 255),  IM_COL32(255, 255, 203, 255),
                                         IM_COL32(245, 203, 91, 255)};
        void StatusGraphic(std::string_view faction, int tier, float plateX, float alpha, bool mirror) {
            constexpr DropShadow kPlateShadow{kBlack, 135.0F, 4.0F, 0.0F, 0.5F};
            const float skew = mirror ? -1.0F : 1.0F;
            const std::array<ImVec2, 4> plate{ImVec2{plateX - 31 * skew, 769.8F}, {plateX + 41 * skew, 769.8F}, {plateX + 31 * skew, 817.0F},
                                              {plateX - 41 * skew, 817.0F}};
            Poly(plate, 4 * std::cos(135 * kPi / 180), Fade(kBlack, alpha * 0.33F));
            Poly(plate, 0, Fade(kTierPlates[std::clamp(tier, 0, 6)], alpha));
            const auto key = ReputationFace(faction, tier);
            if (icons::HasArt(key)) {
                Icon(key, plateX + 7.5F * skew, 777.5F, 105, kSkin, alpha, {&kPlateShadow, &kInkRim}, 0.0F, mirror);
                return;
            }
            Icon(key, plateX, 788, 34, kDark, alpha, kDrop);
        }

        // Each ray's direction and half width in degrees and its length in stage units, read off the art's alpha.
        struct Ray {
            float angle, half, length;
        };
        constexpr Ray kRaysWide[] = {{14.0F, 3.2F, 262}, {38.8F, 3.0F, 266}, {69.5F, 14.2F, 269}, {143.8F, 2.5F, 266}, {167.8F, 6.5F, 264},
                                     {194.2F, 2.0F, 249}, {224.0F, 13.2F, 221}, {319.8F, 9.0F, 227}, {352.8F, 1.5F, 257}};
        constexpr Ray kRaysNarrow[] = {{53.2F, 12.5F, 178}, {131.2F, 15.0F, 186}, {163.2F, 0.5F, 185}, {170.0F, 2.2F, 184}, {184.2F, 1.5F, 184},
                                       {253.8F, 45.0F, 172}, {340.5F, 2.2F, 171}, {349.8F, 0.5F, 170}, {1.5F, 2.8F, 175}};
        template <std::size_t N>
        void Rays(float cx, float cy, const Ray (&rays)[N], float turnDegrees, float scale, ImU32 color) {
            auto* list = fo4::Canvas();
            const auto centre = fo4::Stage(cx, cy);
            const auto clear = color & ~IM_COL32_A_MASK;
            const auto uv = ImGui::GetFontTexUvWhitePixel();
            for (const auto& ray : rays) {
                const float a = (ray.angle + turnDegrees) * kPi / 180.0F, half = ray.half * kPi / 180.0F, r = ray.length * scale;
                const auto p = [&](float angle) { return fo4::Stage(cx + r * std::cos(angle), cy + r * std::sin(angle)); };
                list->PrimReserve(3, 3);
                const auto base = static_cast<ImDrawIdx>(list->_VtxCurrentIdx);
                list->PrimWriteVtx(centre, uv, color);
                list->PrimWriteVtx(p(a - half), uv, clear);
                list->PrimWriteVtx(p(a + half), uv, clear);
                list->PrimWriteIdx(base);
                list->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1));
                list->PrimWriteIdx(static_cast<ImDrawIdx>(base + 2));
            }
        }

        void LevelUp(const ReputationUpdate& update, const Palette& palette, float alpha) {
            const float frame = update.age * 30.0F;
            const float out = std::clamp((162.0F - frame) / 5.0F, 0.0F, 1.0F);
            // Glows: the wide rays at half alpha turning 0.6 degrees a frame; the narrow ones at 84/256, drawn twice (the
            // second turned 132.8 and scaled 0.795), turning 0.9.
            constexpr float kCx = 975.0F, kCy = 817.5F;
            const float f = frame + 2.0F;  // the timeline frame; it starts at 2
            const float glow = LevelUpGlow(f, false);
            if (glow > 0) {
                const auto ray = Tint(IM_COL32(242, 201, 90, 255), palette);
                Rays(kCx, kCy, kRaysWide, 90.0F + 0.6F * (f - 1.0F), 1.0F, Fade(ray, alpha * glow * 0.5F));
                Rays(kCx, kCy, kRaysNarrow, 90.0F + 0.9F * (f - 1.0F), 1.0F, Fade(ray, alpha * glow * 84.0F / 256.0F));
                Rays(kCx, kCy, kRaysNarrow, 222.8F + 0.9F * (f - 1.0F), 0.795F, Fade(ray, alpha * glow * 84.0F / 256.0F));
            }
            const float arrows = LevelUpGlow(f, true);
            if (arrows > 0)
                for (const auto& arrow : LevelUpArrows(f, kCx, kCy)) {
                    if (arrow.alpha <= 0) continue;
                    // A 98.9 x 142.4 up arrow, head 60 tall, shaft 24 wide.
                    const float k = arrow.width / 98.9F, top = arrow.y - 70.2F * k;
                    const auto ink = Fade(Tint(kGold, palette), alpha * arrows * arrow.alpha);
                    Poly(std::array<ImVec2, 3>{ImVec2{arrow.x, top}, {arrow.x + 49.0F * k, top + 60.0F * k}, {arrow.x - 49.0F * k, top + 60.0F * k}}, 0, ink);
                    Box(arrow.x - 12.1F * k, top + 52.0F * k, arrow.x + 12.1F * k, top + 141.4F * k, ink);
                }
            const float text = std::clamp(frame / 16.0F, 0.0F, 1.0F) * out;
            Field(960.8F, 625.9F, 57, update.banner, Fade(Tint(kGold, palette), alpha * text), true, Align::Center, kDrop);
        }
    }

    void ReputationMeter(const ReputationUpdate& update, const Palette& palette, float alpha) {
        Anchor(Edge::Center);
        if (update.levelUp) {
            LevelUp(update, palette, alpha);
            return;
        }
        const float a = alpha * Envelope(update.age, kReputationFade, ReputationLife(update) - 2 * kReputationFade, kReputationFade);
        if (a <= 0) return;
        constexpr float kTrack0 = 823.2F, kTrack1 = 1100.1F, kTop = 795.2F, kBottom = 808.3F;
        const std::array<ImVec2, 5> track{ImVec2{kTrack0, kTop}, {kTrack1 - 6, kTop}, {kTrack1, (kTop + kBottom) / 2}, {kTrack1 - 6, kBottom}, {kTrack0, kBottom}};
        Poly(track, 0, Fade(update.loss ? IM_COL32(127, 71, 60, 255) : kDark, a * 168 / 255));
        Outline(track, 0, Fade(update.loss ? IM_COL32(203, 72, 50, 255) : kDark, a * (update.loss ? 0.5F : 1.0F)), 1.0F);
        constexpr float kFill0 = 823.6F, kFill1 = 1097.3F, kFillTop = 796.5F, kFillBottom = 807.0F;
        const float fill = ReputationFill(update);
        if (fill > 0) {
            const std::array<ImVec2, 5> bar{ImVec2{kFill0, kFillTop}, {kFill1 - 5, kFillTop}, {kFill1, (kFillTop + kFillBottom) / 2},
                                            {kFill1 - 5, kFillBottom}, {kFill0, kFillBottom}};
            auto* list = fo4::Canvas();
            list->PushClipRect(fo4::Stage(kFill0, kFillTop), fo4::Stage(kFill1 + 1, kFillBottom + 1), true);
            const auto color = update.loss ? uicolors::Color(uicolors::Role::Warning, IM_COL32(245, 117, 91, 255)) : kGold;
            Poly(bar, -(kFill1 - kFill0) * (1.0F - fill), Fade(Tint(color, palette), a));
            list->PopClipRect();
        }
        const auto cream = Fade(Tint(kCream, palette), a);
        Field(960, 770.8F, 18, update.title, cream, true, Align::Center, kDrop);
        const float textLeft = 960 - CapsWidth(18 * kCapEm, update.title, true) / 2;
        Icon("reputation." + update.faction, textLeft - 21.75F, 779.1F, 28.2F, Tint(kCream, palette), a, kDrop);
        Field(960, 813.4F, 18, update.standing, Fade(Tint(kCream, palette), a), false, Align::Center, kDrop);
        StatusGraphic(update.faction, update.leftTier, 767.5F, a, false);
        StatusGraphic(update.faction, update.rightTier, 1152.95F, a, true);
    }

    namespace {
        void SubtitleLines(std::string_view speaker, std::string_view text, const Palette& palette, float alpha) {
            constexpr float kSpeakerTop = 841.45F, kTop = 873.45F, kPitch = 29.0F;
            const auto lines = Wrap(text, 24 * kCapEm, 962.95F);
            float widest = speaker.empty() ? 0.0F : CapsWidth(26 * kCapEm, speaker, true);
            for (const auto& line : lines) widest = std::max(widest, CapsWidth(24 * kCapEm, line));
            const float head = speaker.empty() ? kTop : kSpeakerTop, end = kTop + kPitch * static_cast<float>(lines.size());
            const float bottom = styles::overlays::SubtitleBottom(end / 1.5F, (end - head) / 1.5F, widest / 3) * 1.5F, rise = end - bottom;
            styles::overlays::SubtitleBacking(widest / 1.5F, (head - rise) / 1.5F, bottom / 1.5F, palette, alpha);
            Field(960.6F, kSpeakerTop - rise, 26, speaker, Fade(Tint(kGold, palette), alpha), true, Align::Center, kDrop);
            float top = kTop - rise;
            for (const auto& line : lines) {
                Field(960.6F, top, 24, line, Fade(Tint(kCream, palette), alpha), false, Align::Center, kDrop);
                top += kPitch;
            }
        }
    }

    void RadioFlyoutPanel(const RadioFlyout& radio, const Palette& palette, float alpha) {
        const auto pose = RadioFlyoutPose(radio);
        const float a = alpha * pose.alpha;
        if (radio.offAge >= kRadioRollOff) return;
        if (a > 0) {
            Anchor(Edge::Right);
            const float dx = pose.dx;
            // The bar runs off screen.
            const std::array<ImVec2, 4> bar{ImVec2{1704.0F, 719.1F}, {1991.1F, 719.1F}, {1991.1F, 762.3F}, {1718.4F, 762.3F}};
            Poly(bar, dx, Fade(IM_COL32(20, 22, 23, 255), a));
            Outline(bar, dx, Fade(IM_COL32(59, 75, 87, 255), a), 1.0F);
            constexpr float kWave0 = 1736.4F, kWave1 = 1883.4F, kMid = 742.1F;
            auto* list = fo4::Canvas();
            const int frame = static_cast<int>(radio.age * 30.0F) % 91;
            const auto bars = [&](int f, ImU32 color, float widen) {
                constexpr int kBars = 98;
                for (int i = 0; i < kBars; ++i) {
                    const unsigned h = (static_cast<unsigned>(f) * 2654435761U) ^ (static_cast<unsigned>(i) * 40503U);
                    const float r = static_cast<float>((h >> 8) % 1000U) / 1000.0F;
                    const float x = kWave0 + 1.5F * static_cast<float>(i) + 0.75F;
                    const float envelope = 0.25F + 0.75F * std::sin(kPi * static_cast<float>(i) / kBars);
                    const float height = radio.speaking ? 11.0F * r * r * envelope : 0.0F;
                    const float width = 0.2F + 1.2F * static_cast<float>((h >> 4) % 10U) / 10.0F + widen;
                    if (height > 0.5F)
                        list->AddRectFilled(fo4::Stage(x + dx - width / 2, kMid - height), fo4::Stage(x + dx + width / 2, kMid + height), color);
                }
            };
            bars(frame + 1, Fade(IM_COL32(58, 137, 208, 255), a * 0.25F), 3.0F);
            bars(frame + 90, Fade(IM_COL32(51, 102, 255, 255), a * 0.15F), 0.0F);
            bars(frame, Fade(kWhite, a), 0.0F);
            list->AddRectFilled(fo4::Stage(kWave0 + dx, kMid - 0.375F), fo4::Stage(kWave1 + dx, kMid + 0.375F), Fade(kWhite, a));
            const std::array<ImVec2, 5> panel{ImVec2{1642.3F, 548.0F}, {1921.3F, 548.0F}, {1973.5F, 557.9F}, {1973.5F, 719.9F}, {1703.5F, 719.9F}};
            Poly(panel, dx, Fade(IM_COL32(32, 36, 36, 255), a));
            list->AddRectFilledMultiColor(fo4::Stage(1830 + dx, 549), fo4::Stage(1972 + dx, 719), Fade(IM_COL32(58, 65, 65, 255), a * 0.6F),
                                          Fade(IM_COL32(58, 65, 65, 255), a * 0.6F), 0, 0);
            Outline(panel, dx, Fade(IM_COL32(127, 164, 196, 255), a), 2.0F);
            Icon("dailyops.logo", 1730 + dx, 622, 95, IM_COL32(43, 127, 192, 255), a * 0.5F);
            if (icons::HasArt(radio.portrait)) Icon(radio.portrait, 1805.7F + dx, 626.3F, 154, kWhite, a);
            else Icon(radio.portrait, 1805.7F + dx, 615, 90, IM_COL32(127, 183, 250, 255), a * 0.6F);
            constexpr DropShadow kRadioGlow{IM_COL32(0, 153, 255, 255), 0.0F, 0.0F, 24.0F, 1.0F};
            Field(1803.65F + dx, 691.3F, 18, Upper(radio.speaker), Fade(IM_COL32(127, 183, 250, 255), a), true, Align::Center, {&kRadioGlow, &kShadow});
        }
        if (radio.subtitle.empty() || radio.offAge >= 0) return;
        Anchor(Edge::Center);
        const float sa = alpha * std::clamp(radio.age / 0.25F, 0.0F, 1.0F);
        SubtitleLines(radio.speaker, radio.subtitle, palette, sa);
    }

    void CasinoWidget(const CasinoResult& result, const Palette&, float alpha) {
        const float in = std::clamp(result.age * 30.0F / 15.0F, 0.0F, 1.0F);
        const float out = std::clamp((result.age - kCasinoFadeOut) * 30.0F / 26.0F, 0.0F, 1.0F);
        const float a = alpha * in * (1.0F - out);
        if (a <= 0) return;
        const float dx = (301.55F - 786.8F) * (1.0F - in) + (-17.35F - 786.8F) * out;
        Anchor(Edge::Center);
        auto* list = fo4::Canvas();
        const auto box = [&](float x0, float y0, float x1, float y1, ImU32 color, float rounding, ImDrawFlags flags = 0) {
            list->AddRectFilled(fo4::Stage(x0 + dx, y0), fo4::Stage(x1 + dx, y1), Fade(color, a), fo4::Px(rounding), flags);
        };
        constexpr auto kLeft = ImDrawFlags_RoundCornersTopLeft | ImDrawFlags_RoundCornersBottomLeft;
        constexpr auto kRight = ImDrawFlags_RoundCornersTopRight | ImDrawFlags_RoundCornersBottomRight;
        const auto frame = [&](float inset, ImU32 color) {
            box(781.9F + inset, 44.6F + inset, 1200.0F, 464.9F - inset, color, std::max(16.0F - inset, 2.0F), kLeft);
            box(1100.0F, 44.6F + inset, 1523.4F - inset, 464.9F - inset, color, std::max(42.0F - inset, 2.0F), kRight);
        };
        frame(0, kBlack);
        frame(3, IM_COL32(226, 223, 209, 255));
        // The felt texture is not drawn, only its tone: it darkens the fills (#376C2C, #234319) to about 0.79 (44,85,34).
        frame(13, IM_COL32(43, 85, 35, 255));
        constexpr float kSection = 1172.0F;
        box(794.9F, 57.6F, kSection, 451.9F, IM_COL32(28, 53, 20, 255), 120, ImDrawFlags_RoundCornersTopRight);
        list->PushClipRect(fo4::Stage(1000 + dx, 57.6F), fo4::Stage(1200 + dx, 451.9F), true);
        list->AddRect(fo4::Stage(791.9F + dx, 50.6F), fo4::Stage(kSection + 3 + dx, 458.9F), Fade(kBlack, a), fo4::Px(124),
                      ImDrawFlags_RoundCornersTopRight, fo4::Px(13));
        list->AddRect(fo4::Stage(791.9F + dx, 50.6F), fo4::Stage(kSection + 3 + dx, 458.9F), Fade(IM_COL32(226, 223, 209, 255), a), fo4::Px(124),
                      ImDrawFlags_RoundCornersTopRight, fo4::Px(8));
        list->PopClipRect();
        frame(4, 0);
        if (result.game == CasinoResult::Game::Roulette) {
            RouletteWheel(972.6F + dx, 261.0F, RouletteSpin(result.age), a);
            Icon("casino.roulette.dealer", 972.0F + dx, 266.5F, 173, kSkin, a, {nullptr, &kInkRim});
        } else {
            // The pack mask is cut at the rail, which is drawn in its own colours.
            constexpr float kRail = 323.0F, kTable0 = 794.9F, kTable1 = 1160.0F;
            list->PushClipRect(fo4::Stage(kTable0 + dx, 57.6F), fo4::Stage(kTable1 + dx, kRail), true);
            Icon("casino.dice.dealer", 991.7F + dx, 276.8F, icons::HasArt("casino.dice.dealer") ? 342.0F : 200.0F, kSkin, a,
                 {nullptr, &kInkRim});
            list->PopClipRect();
            box(kTable0, kRail, kTable1, 328.6F, IM_COL32(14, 5, 4, 255), 0);
            box(kTable0, 328.6F, kTable1, 348.0F, IM_COL32(151, 121, 45, 255), 0);
            box(kTable0, 348.0F, kTable1, 451.9F, IM_COL32(18, 68, 45, 255), 3, ImDrawFlags_RoundCornersBottomLeft);
        }
        constexpr float kBox0 = 1195.9F, kBox1 = 1457.4F, kBoxTop = 149.9F, kBoxBottom = 404.8F, kCx = (kBox0 + kBox1) / 2, kCy = 277.3F;
        box(kBox0, kBoxTop, kBox1, kBoxBottom, kBlack, 22);
        box(kBox0 + 2, kBoxTop + 2, kBox1 - 2, kBoxBottom - 2, kWhite, 20);
        box(kBox0 + 4, kBoxTop + 4, kBox1 - 4, kBoxBottom - 4, IM_COL32(255, 252, 236, 255), 18);
        const float reveal = (result.age - CasinoReveal(result)) * 30.0F;  // frames since the number box appears
        const float fill = std::clamp(reveal / 14.0F, 0.0F, 1.0F);
        if (fill < 1) {
            // The "?" pulses 1.99 -> 1.16 -> 2.36 -> 1.99 over 40 frames, then shrinks away from frame 45.
            const float t = std::fmod(result.age * 30.0F, 40.0F) / 40.0F;
            const float pulse = t < 0.33F ? 1.99F - 0.83F * t / 0.33F : t < 0.66F ? 1.16F + 1.2F * (t - 0.33F) / 0.33F : 2.36F - 0.37F * (t - 0.66F) / 0.34F;
            const float gone = std::clamp((reveal - 3.0F) / 8.0F, 0.0F, 1.0F);
            const float size = 52.0F * pulse * (1.0F - gone);
            if (size > 1)
                Field(kCx + dx, kCy - size * 0.62F, size, "?", Fade(Tint(kGold), a * (1.0F - gone)), true, Align::Center,
                      kDrop);
        }
        if (reveal >= 0) {
            const bool roulette = result.game == CasinoResult::Game::Roulette;
            const ImU32 fills[] = {IM_COL32(255, 252, 236, 255), IM_COL32(124, 15, 12, 255), IM_COL32(28, 21, 12, 255), IM_COL32(34, 104, 38, 255)};
            if (roulette && result.color != CasinoResult::Color::None)
                box(kBox0 + 4, kBoxTop + 4, kBox1 - 4, kBoxBottom - 4, Fade(fills[static_cast<int>(result.color)], fill), 18);
            if (reveal >= 5) {
                const float pop = std::clamp((reveal - 5.0F) / 8.0F, 0.0F, 1.0F);
                const float scale = pop < 1 ? 0.30F + 0.45F * pop : 0.75F - 0.039F * std::clamp((reveal - 13.0F) / 10.0F, 0.0F, 1.0F);
                if (roulette) list->AddCircleFilled(fo4::Stage(kCx + dx, kCy), fo4::Px(90.5F), Fade(IM_COL32(226, 223, 209, 255), a), 48);
                const float size = 200.0F * scale;
                Field(kCx + dx + 30.0F * (1.0F - pop), kCy - size * 0.62F, size, std::to_string(result.number), Fade(kBlack, a * pop), true,
                      Align::Center);
            }
            if (roulette && reveal >= 7 && !result.colorName.empty())
                Field(1328 + dx, 362, 20, result.colorName, Fade(IM_COL32(226, 223, 209, 255), a), true, Align::Center,
                      kDrop);
        }
        const float verdict = std::clamp((reveal - 31.0F) / 4.0F, 0.0F, 1.0F);
        if (verdict > 0)
            Field(1331 + dx, 79, 61.8F, result.verdict, Fade(IM_COL32(235, 231, 217, 255), a * verdict), true, Align::Center,
                  kDrop);
        Field(1329 + dx, 406, 28.8F, result.bet, Fade(IM_COL32(223, 220, 204, 255), a), true, Align::Center, kDrop);
    }

    void CasinoFanfareBurst(const CasinoFanfare& fanfare, const Palette&, float alpha) {
        using Kind = CasinoFanfare::Kind;
        struct Reel {
            float x, y, start;
        };
        struct Look {
            const char* key;
            float ox, oy, scale, cx, cy, size;
            ImU32 tint;
            std::array<Reel, 5> reels;
            int reelCount;
        };
        constexpr ImU32 kMachine = IM_COL32(193, 31, 39, 255), kLoser = IM_COL32(101, 10, 13, 255), kRibbon = IM_COL32(255, 225, 186, 255);
        static constexpr Look kLooks[] = {
            {"casino.slots3", 907.45F, 381.3F, 0.518F, 926.0F, 377.1F, 230.0F, kMachine, {{{-113.7F, -0.1F, 14}, {1.4F, -0.05F, 20}, {114.75F, -0.05F, 23}}}, 3},
            {"casino.slots5", 898.8F, 360.1F, 0.56F, 938.8F, 360.6F, 379.0F, kMachine,
             {{{-185.4F, 11.6F, 14}, {-73.7F, 11.6F, 20}, {41.6F, 11.6F, 23}, {154.8F, 11.6F, 28}, {266.9F, 11.6F, 33}}}, 5},
            {"casino.slots.lose", 922.95F, 381.3F, 0.518F, 906.75F, 382.6F, 256.0F, kLoser, {}, 0},
            {"casino.derby.win", 891.5F, 377.0F, 1.0F, 891.5F, 377.0F, 248.0F, kRibbon, {}, 0},
            {"casino.derby.lose", 887.0F, 385.5F, 1.0F, 887.0F, 385.5F, 222.0F, kRibbon, {}, 0}};
        const auto& look = kLooks[static_cast<int>(fanfare.kind)];
        const float out = std::clamp(fanfare.age - kFanfareFadeOut, 0.0F, 1.0F);
        const float a = alpha * (1.0F - out);
        if (a <= 0) return;
        Anchor(Edge::Center);
        const float frame = fanfare.age * 30.0F;
        const float grow = std::clamp((frame - 1.0F) / 7.0F, 0.0F, 1.0F);
        const float rays = grow * std::clamp((80.0F - frame) / 72.0F, 0.0F, 1.0F);
        const bool lose = fanfare.kind == Kind::SlotsLose || fanfare.kind == Kind::DerbyLose;
        if (rays > 0)
            Burst(look.cx, look.cy, 184.0F * grow, 16, -2.4F * kPi / 180.0F * frame,
                  Fade(lose ? IM_COL32(255, 0, 32, 255) : IM_COL32(221, 189, 32, 255), a * rays * 89.0F / 255.0F));
        const float pop = FanfareArtScale(fanfare.age);
        Icon(look.key, look.cx, look.cy, look.size * pop, look.tint, a, {nullptr, &kInkRim});
        auto* list = fo4::Canvas();
        const auto place = [&](float x, float y) {
            return ImVec2{look.cx + (look.ox + x * look.scale - look.cx) * pop, look.cy + (look.oy + y * look.scale - look.cy) * pop};
        };
        const float unit = look.scale * pop;
        for (int r = 0; r < look.reelCount; ++r) {
            const auto& at = look.reels[r];
            const auto reel = SlotReelAt(frame - at.start + 1.0F);
            const auto c = place(at.x, at.y);
            const auto lo = fo4::Stage(c.x - 49 * unit, c.y - 56 * unit), hi = fo4::Stage(c.x + 49 * unit, c.y + 56 * unit);
            list->AddRectFilled(lo, hi, Fade(IM_COL32(255, 196, 46, 255), a));
            list->AddCircleFilled(fo4::Stage(c.x, c.y), fo4::Px(40 * unit), Fade(IM_COL32(255, 236, 160, 255), a * 0.7F), 32);
            list->PushClipRect(lo, hi, true);
            for (int i = 0; i < reel.count; ++i) {
                const auto cap = fo4::Stage(c.x + 2.15F * unit, c.y + reel.caps[i] * unit);
                list->AddCircleFilled(cap, fo4::Px(39 * unit), Fade(IM_COL32(200, 6, 4, 255), a), 32);
                list->AddCircle(cap, fo4::Px(39 * unit), Fade(IM_COL32(110, 11, 9, 255), a), 32, fo4::Px(3 * unit));
                list->AddCircle(cap, fo4::Px(27 * unit), Fade(IM_COL32(255, 252, 236, 255), a * 0.9F), 32, fo4::Px(4 * unit));
            }
            if (reel.glow > 0) list->AddRectFilled(lo, hi, Fade(IM_COL32(255, 255, 175, 255), a * reel.glow * 0.6F));
            list->PopClipRect();
            list->AddRect(lo, hi, Fade(kInk, a), 0, 0, fo4::Px(2));
        }
        const float flash = frame >= 7 && frame < 20 ? 1.0F - (frame - 7.0F) / 13.0F : 0.0F;
        if (flash > 0) Icon(look.key, look.cx, look.cy, look.size * pop, IM_COL32(255, 255, 230, 255), a * flash * 0.6F);
    }

    void VatsLabels(const VatsOverlay& vats, const Palette& palette, float alpha) {
        if (alpha <= 0) return;
        Anchor(Edge::Center);
        constexpr ImU32 kNavy = IM_COL32(24, 42, 64, 255);
        const auto ink = palette.hud;
        const auto anchors = VatsLayout(vats.parts, vats.top);
        auto* list = fo4::Canvas();
        for (std::size_t i = 0; i < vats.parts.size(); ++i) {
            const auto& part = vats.parts[i];
            if (!part.visible) continue;
            const bool selected = static_cast<int>(i) == vats.selected;
            const float a = alpha * (selected ? VatsPulse(vats.age) : 1.0F);
            const float x = anchors[i].x, y = anchors[i].y;
            Box(x - 38.9F, y - 40.6F, x + 37.8F, y + 1.3F, Fade(kNavy, a * 216 / 255));
            for (int ring = 0; ring < 4; ++ring) {
                const float inset = static_cast<float>(ring) * 3.0F;
                list->AddRect(fo4::Stage(x - 38.6F + inset, y - 40.4F + inset), fo4::Stage(x + 37.6F - inset, y + 1.1F - inset),
                              Fade(ink, a * 0.25F * (1.0F - static_cast<float>(ring) / 4.0F)), 0.0F, 0, fo4::Px(3.0F));
            }
            Field(x - 0.6F, y - 42.6F, 33, std::format("{}%", std::clamp(part.chance, 0, 100)), Fade(ink, a), true, Align::Center, kDrop);
            if (selected) Field(x, y - 71.9F, 24, Upper(part.name), Fade(ink, a), true, Align::Center, kDrop);
            if (selected || part.health < 1.0F) {
                for (int ring = 1; ring <= 3; ++ring) {
                    const float grow = static_cast<float>(ring) * 1.5F;
                    list->AddRect(fo4::Stage(x - 28.4F - grow, y + 4.1F - grow), fo4::Stage(x + 27.2F + grow, y + 20.0F + grow),
                                  Fade(ink, a * 0.35F * (1.0F - static_cast<float>(ring - 1) / 3.0F) * 0.5F), fo4::Px(2.0F), 0, fo4::Px(1.5F));
                }
                list->AddRectFilled(fo4::Stage(x - 28.4F, y + 4.1F), fo4::Stage(x + 27.2F, y + 20.0F), Fade(kNavy, a * 216 / 255), fo4::Px(2.0F));
                const float health = std::clamp(part.health, 0.0F, 1.0F);
                if (health > 0) list->AddRectFilled(fo4::Stage(x - 23.5F, y + 8.6F), fo4::Stage(x - 23.5F + 46.0F * health, y + 15.5F), Fade(ink, a));
            }
        }
        if (!vats.hintBar) return;
        // The hints sit bottom centre at y 928.
        const auto back = fusionhud::i18n::Text("$FusionHUD_Return", "Return"), part = fusionhud::i18n::Text("$FusionHUD_Part", "Part"),
                   target = fusionhud::i18n::Text("$FusionHUD_Target", "Target"), critical = fusionhud::i18n::Text("$FusionHUD_Critical", "Critical");
        std::vector<fo4::Hint> hints{{FUSIONUI_PAD_B, "Tab", back.c_str()}};
        if (vats.parts.size() > 1) hints.push_back({FUSIONUI_PAD_RS, "Mousewheel", part.c_str()});
        hints.push_back({FUSIONUI_PAD_DPAD_RIGHT, "Z/C", target.c_str()});
        if (vats.critical) hints.push_back({FUSIONUI_PAD_Y, "Space", critical.c_str(), true, true});
        fo76::HintBar(hints, 928.0F, 960.0F, fo76::theme::Hud(fo76::theme::Ink), 1.0F, true, false);
    }

    namespace {
        // The top-left notice at 1080p: a window with a 2 px HUD-colour bar over its left edge, the
        // art 15 in and the text 139 in, 26 pt text on a 31 pitch, so three lines make its 115 tall card.
        constexpr float kNoticeLeft = 73,  /* the "HP" label's left edge */ kNoticeTop = 120, kNoticeWidth = 520, kNoticeInset = 15, kNoticeRightInset = 21, kNoticePadY = 11;
        constexpr float kNoticeSize = 26, kNoticePitch = 31, kNoticeGap = 6;
        struct NoticeIcon {
            std::string_view key;
            float size = 0, centerX = 0, centerY = 0, textX = kNoticeInset;
            std::string_view skin{};  // full-colour art: key is the whole head in hair colour, skin the layer over it
        };
        // Three tutorial heads, one picked at random, in their own colours.
        constexpr std::array<NoticeIcon, 3> kNoticeHeads{{{"fo76.tutorial.head0", 86, 52, 52, 139, "fo76.tutorial.head0.skin"},
                                                          {"fo76.tutorial.head1", 86, 52, 52, 139, "fo76.tutorial.head1.skin"},
                                                          {"fo76.tutorial.head2", 86, 52, 52, 139, "fo76.tutorial.head2.skin"}}};
        constexpr ImU32 kHeadHair = IM_COL32(0xFF, 0xEB, 0x33, 255), kHeadSkin = IM_COL32(0xFF, 0xE1, 0xBA, 255);
        constexpr NoticeIcon kNoticeRadio{"fo4.hud.radio", 26, 28, 26, 51};
        constexpr NoticeIcon kNoticeQuest{"hud.quest", 22, 28, 26, 51};

        float NoticeCard(float y, std::string_view text, const Palette& palette, float a, const NoticeIcon& icon = {}) {
            const auto lines = core::linebreak::Lines(text, kNoticeWidth - icon.textX - kNoticeRightInset, [](const char* from, const char* to) {
                return PadCapsWidth(kNoticeSize * kCapEm, {from, static_cast<std::size_t>(to - from)});
            });
            const float height = std::max(static_cast<float>(lines.size()) * kNoticePitch, icon.size) + 2 * kNoticePadY, bottom = y + height;
            Window(kNoticeLeft, y, kNoticeLeft + kNoticeWidth, bottom, a);
            Box(kNoticeLeft - 1, y - 1, kNoticeLeft, bottom, Fade(palette.hud, a));
            if (!icon.skin.empty()) {
                Icon(icon.key, kNoticeLeft + icon.centerX, y + icon.centerY, icon.size, Tint(kHeadHair, palette), a, kDrop);
                Icon(icon.skin, kNoticeLeft + icon.centerX, y + icon.centerY, icon.size, Tint(kHeadSkin, palette), a);
            } else if (!icon.key.empty()) Icon(icon.key, kNoticeLeft + icon.centerX, y + icon.centerY, icon.size, palette.hud, a, kDrop);
            float top = y + kNoticePadY;
            for (const auto& line : lines) {
                Field(kNoticeLeft + icon.textX, top, kNoticeSize, line, Fade(Tint(kCream, palette), a), false, Align::Left, kDrop);
                top += kNoticePitch;
            }
            return bottom;
        }
    }

    void MessageList(const Messages& list, const Palette& palette, float alpha) {
        Anchor(Edge::Left);
        float y = fusionui::styles::hudDraw::NoticeTop(kNoticeTop);
        for (const auto& message : list.messages) {
            const float a = alpha * message.alpha;
            y = NoticeCard(y, message.text, palette, a, message.radio ? kNoticeRadio : NoticeIcon{}) + kNoticeGap;
        }
        fusionui::fo4::hud::Part objectives(fusionui::fo4::hud::LayoutId::Objectives);
        Anchor(Edge::Left);
        for (const auto& objective : list.objectives) {
            const float a = alpha * objective.alpha * (objective.completed ? 0.6F : 1.0F);
            y = NoticeCard(y, objective.text, palette, a, kNoticeQuest) + kNoticeGap;
        }
        if (!list.messages.empty() || !list.objectives.empty()) fusionui::styles::hudDraw::ReserveNotice(y);
    }

    void SubtitleText(const Subtitle& subtitle, const Palette& palette, float alpha) {
        Anchor(Edge::Center);
        const float a = alpha * subtitle.alpha;
        SubtitleLines(subtitle.speaker, subtitle.text, palette, a);
    }

    void VaultBoyFrame(const VaultBoySlot& slot, const Palette& palette, float alpha) {
        Anchor(Edge::Center);
        // The banner's drop (HudPanels.cpp RewardBanner), so the art stays directly under the title.
        const float drop = core::hud::styles::Fo76QuestBannerDrop(fusionui::styles::hudDraw::NoticeTop(0, core::hud::styles::NoticeGroup::Center));
        const float kTop = core::hud::styles::kFo76VaultBoyTop + drop - core::hud::styles::Fo76BannerLift(fo4::hud::layout::CurrentFamily());
        constexpr float kHeight = core::hud::styles::kFo76VaultBoyHeight;
        constexpr float kWidth = kHeight * 550 / 400, kLeft = 960 - kWidth / 2;
        if (!slot.preview) return fusionhud::styles::RecordBox(fo4::Canvas(), fo4::Stage(kLeft, kTop), fo4::Stage(kLeft + kWidth + 1, kTop + kHeight + 1));
        const auto ink = Fade(Tint(kCream, palette), alpha);
        Panel(kLeft, kTop, kLeft + kWidth, kTop + kHeight, 0, ink);
        Field(960, kTop + kHeight / 2 - 14, 24, fusionhud::i18n::Text("$FusionHUD_VaultBoyCaps", "VAULT BOY"), ink, true, Align::Center, kDrop);
    }

    void LocationText(const LocationName& location, const Palette& palette, float alpha) {
        Anchor(Edge::Left);
        Field(73, 940, 26, Upper(location.text), Fade(palette.hud, alpha * location.alpha), true, Align::Left, kDrop);
    }

    void FatigueGain(const FatigueWarning& fatigue, const Palette& palette, float alpha) {
        Anchor(Edge::Right);
        Caps(1474, 1000, 16, fusionhud::i18n::Text("$FusionHUD_FatigueGain", "+FATIGUE"), Fade(WarningInk(palette), alpha * fatigue.alpha), false, Align::Right, 1.3F, kDrop);
    }

    void FlashlightIndicator(const Flashlight& light, const Palette& palette, float alpha) {
        Anchor(Edge::Right);
        Icon("fo4.hud.flashlight", 1880, 931, 30, palette.hud, alpha * light.alpha, kDrop);
    }

    void FusionCoreGauge(const FusionCore& core, const Palette& palette, float alpha) {
        namespace fc = fusionhud::fusioncore;
        Anchor(Edge::Right);
        const bool empty = fc::Empty(core.charge);
        const auto hud = Fade(palette.hud, alpha);
        const auto warning = Fade(WarningInk(palette), alpha);
        constexpr float kRight = 1846, kTop = 770, kCap = 16, kMeter = 150, kIcon = 26;
        const auto count = fc::Count(core.cores);
        const auto percent = fc::Percent(core.charge);
        Caps(kRight, kTop, kCap, count, hud, true, Align::Right, 0.0F, kDrop);
        float x = kRight - CapsWidth(kCap, count) - 14;
        Caps(x, kTop, kCap, percent, empty ? warning : hud, false, Align::Right, 0.0F, kDrop);
        x -= CapsWidth(kCap, "100%") + 12;
        Panel(x - kMeter, kTop + 2, x, kTop + 14, Fade(kBlack, alpha * 0.5F), Fade(palette.hud, alpha * 0.5F));
        if (core.charge > 0) Fill(x - kMeter + 2, kTop + 4, x - kMeter + 2 + (kMeter - 4) * std::clamp(core.charge, 0.0F, 1.0F), kTop + 12, palette.hud, alpha);
        Icon(fc::kIcon, x - kMeter - 12 - kIcon / 2, kTop + 8, kIcon, palette.hud, alpha, kDrop);
        if (empty) Caps(kRight, kTop - 28, kCap, Upper(fusionhud::i18n::Text("$FusionHUD_FusionCoreEmpty", "FUSION CORE EMPTY")), warning, true, Align::Right, 0.0F, kDrop);
    }

    void PowerArmorWarningPlate(const PowerArmorWarning& warning, const Palette& palette, float alpha) {
        Anchor(Edge::Center);
        const float a = alpha * warning.alpha;
        const auto text = Upper(warning.text);
        constexpr float kCap = 17, kTop = 690, kBottom = 728;
        const float half = std::min(CapsWidth(kCap, text), 760.0F) / 2 + 20;
        Panel(960 - half, kTop, 960 + half, kBottom, Fade(kBlack, a * 0.6F), Fade(WarningInk(palette), a * 0.8F));
        Caps(960, kTop + 11, kCap, text, Fade(WarningInk(palette), a), false, Align::Center, 0.0F, kDrop);
    }

    void TutorialPopup(const Tutorial& tutorial, const Palette& palette, float alpha) {
        Anchor(Edge::Left);
        const float bottom = NoticeCard(fusionui::styles::hudDraw::NoticeTop(kNoticeTop), tutorial.text, palette, alpha * tutorial.alpha,
                                        kNoticeHeads[static_cast<std::size_t>(std::clamp(tutorial.head, 0, 2))]);
        fusionui::styles::hudDraw::ReserveNotice(bottom);
    }

}
