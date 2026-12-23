#include "styles/fo76/HudExtras.h"
#include "core/HudAnim.h"
#include "core/IconRuns.h"
#include "core/InventoryRows.h"
#include "core/HoverCardRules.h"
#include "fusionhud/QuickLootPlace.h"
#include "fusionhud/TeamLayout.h"
#include "styles/fo76/ChallengeTimeline.h"
#include "styles/fo76/HudWidgets.h"
#include "styles/fo76/RewardTimelines.h"
#include "core/OverlayStyles.h"
#include "core/QuickLootLayout.h"
#include "styles/HudWidgets.h"
#include "styles/CurrencyColors.h"
#include "styles/Frames.h"
#include "screens/Fallback.h"
#include "core/HintBarMirror.h"
#include "hud/UiText.h"
#include "styles/RecordBox.h"

#include <imgui_internal.h>
#include <algorithm>
#include <cstdlib>
#include <format>
#include <span>

#include "styles/ConditionNumbers.h"

namespace fusionui::fo76::hud {
    namespace {
        using namespace draw;
        using core::hud::EaseOut;
        using core::hud::Envelope;
        using fo4::hud::Anchor;
        using fo4::hud::Edge;

        constexpr ImU32 kBlack = IM_COL32(0, 0, 0, 255);
        constexpr ImU32 kCream = IM_COL32(255, 255, 203, 255);
        constexpr ImU32 kGold = IM_COL32(245, 203, 91, 255);
        constexpr ImU32 kFlyoutBar = IM_COL32(8, 10, 12, 255);
        constexpr ImU32 kFanfare = IM_COL32(24, 28, 29, 255);

        // Shadows: names drop 3 with blur 4, titles and descriptions drop 2 with blur 4; fanfare names add a #181c1d inner drop.

        void LootConditionFill(float, float, float, float, float, ImU32);

        void LootConditionBar(float left, float top, float width, float condition, float threshold, ImU32 ink) {
            LootConditionFill(left, top, width, condition, threshold, ink);
            const auto mode = styles::conditionNumbers.load();
            if (mode == styles::ConditionNumbers::Off || !std::isfinite(condition)) return;
            const auto label = styles::ConditionPercent(condition);
            const float tw = CapsWidth(10, label, true);
            if (tw + 6 > width) return;
            const float x = styles::ConditionTextX(mode, left, width, tw, 3);
            Box(x - 2, top - 3, x + tw + 2, top + 9, Fade(kBlack, .75F));
            Caps(x, top - 2, 10, label, ink, true, Align::Left, 0, kDrop);
        }

        void LootConditionFill(float left, float top, float width, float condition, float threshold, ImU32 ink) {
            const auto fill = core::inventory::ConditionBar(condition);
            if (fill.dim <= 0) return;
            const float end = left + width;
            const float x = end - width * threshold;
            left = end - width * fill.dim;
            if (threshold > 0 && threshold < 1 && fill.bright == 0 && left < x + 2.5F) {
                // Box uses inclusive coordinates. Keep three continuous pixels through the notch.
                Box(left, top + 2, end, top + 4, ink);
                for (int i = 0; i < 2; ++i) {
                    const float half = 2.5F - i;
                    for (float y : {top + i, top + 6 - i}) {
                        if (x - half >= left) Box(left, y, std::min(end, x - half), y, ink);
                        if (x + half <= end) Box(std::max(left, x + half), y, end, y, ink);
                    }
                }
            } else {
                Box(left, top, end, top + 6, ink);
            }
            if (fill.bright > 0) {
                const auto contrast = (ink & IM_COL32_A_MASK) | ((~ink) & ~IM_COL32_A_MASK);
                Box(end - width * fill.bright, top + 2, end, top + 4, contrast);
            }
        }

        void LootPanel(float left, float top, float right, float bottom, float alpha) {
            const auto scheme = theme::Scheme();
            Panel(left, top, right, bottom, Fade(modern::theme::SchemeFill(theme::SchemeLook(scheme, theme::LootBody, IM_COL32(8, 20, 26, 110))), alpha),
                  Fade(theme::SchemeLook(scheme, theme::LootStroke, IM_COL32(4, 16, 28, 220)), alpha));
        }

        void FadeBar(float x0, float solid, float x1, float y0, float y1, ImU32 color, float alpha) {
            auto* list = fo4::Canvas();
            const auto c = Fade(color, alpha), clear = Fade(color, 0);
            list->AddRectFilled(fo4::Stage(x0, y0), fo4::Stage(solid, y1), c);
            list->AddRectFilledMultiColor(fo4::Stage(solid, y0), fo4::Stage(x1, y1), c, clear, clear, c);
        }

        // Each announcement plays its roll-on to the stop frame, holds until the show timer runs out, then plays its
        // roll-off. The timer is at least kShow and never shorter than the roll-on; LOCATION DISCOVERED plays straight through.
        // 30 fps.
        constexpr float kShow = 4.0F;
        using Segments = core::hud::ClipSegments;
        Segments SegmentsOf(const Reward& reward, bool described) {
            switch (reward.kind) {
            case RewardKind::QuestStarted: return {2, 230, 231, 260};                     // rollOn / rollOff
            case RewardKind::Rewards: return {2, 234, 235, 265};                          // rollOn / rollOff
            case RewardKind::Legendary: return {2, 119, 120, 150};                        // rollOn / rollOff
            case RewardKind::Discovered: return {2, 136, 136, 136};                       // plays through
            default: return described ? Segments{61, 81, 82, 133} : Segments{2, 19, 20, 60};  // rollOnDesc or rollOn
            }
        }
        float Track(std::span<const std::uint8_t> alpha, float frame) {
            const std::size_t n = alpha.size();
            const float at = std::clamp(frame - 1.0F, 0.0F, static_cast<float>(n - 1));
            const auto i = static_cast<std::size_t>(at);
            const float t = at - static_cast<float>(i), a = alpha[i], b = alpha[std::min(i + 1, n - 1)];
            return (a + (b - a) * t) / 255.0F;
        }
        bool Described(const Reward& reward) {
            return !reward.description.empty() && (reward.kind == RewardKind::QuestCompleted || reward.kind == RewardKind::EventCompleted);
        }

        // Places a found item's model and text in the left column; returns the text's top. The model's square goes to the game (RewardModelBox).
        float FoundItemTop(const Reward& reward, float height, ImU32 ink) {
            constexpr float kCentre = 230, kWidth = 460, kIconWidth = 200, kIconHeight = 100, kIconGap = 16;
            using Id = fo4::hud::LayoutId;
            using core::hud::styles::NoticeGroup;
            const float unit = screens::detail::NativeGameStyle() ? 1.5F : 1.0F;  // the other styles reserve notices in 720-line units
            const float free = unit * std::max(fusionui::styles::hudDraw::NoticeTop(0), fusionui::styles::hudDraw::NoticeTop(0, NoticeGroup::Quest));
            float floor = 960;
            for (const auto id : {Id::Health, Id::Radiation, Id::Magicka, Id::Weapon, Id::Effects, Id::Compass, Id::Team}) {
                // Default places, as the notices reserve theirs: through the card's own move and scale they would move with it.
                const auto box = fo4::hud::layout::DefaultBox(id);
                if (!box.Empty() && box.y0 > 540 && box.x0 < kWidth) floor = std::min(floor, box.y0 - 12);
            }
            auto& slot = common::ContextSlot<core::hud::styles::FoundItemSlot>();
            const bool same = slot.id == reward.id && slot.age <= reward.age;
            const auto place = core::hud::styles::PlaceFoundItem(free, floor, height, reward.form != nullptr, same ? slot.textTop : 0,
                                                                  reward.icon ? kIconHeight + kIconGap : 0);
            slot.id = reward.id;
            slot.age = reward.age;
            slot.textTop = place.textTop;
            if (place.side > 0) {
                const auto min = fo4::Stage(kCentre - place.side / 2, place.modelTop), max = fo4::Stage(kCentre + place.side / 2, place.modelTop + place.side);
                fusionhud::styles::RecordBox(fo4::Canvas(), min, max);
                slot.frame = ImGui::GetFrameCount();
                slot.box = {min.x, min.y, max.x, max.y};
            }
            const float iconHeight = core::hud::styles::FoundItemIconHeight(free, place.textTop, kIconHeight, kIconGap);
            if (const auto unit1 = reward.icon && iconHeight > 0 ? core::iconruns::FitRuns(*reward.icon, 0, 0, 1) : std::nullopt) {
                const float wide = -2 * unit1->left, tall = -2 * unit1->top, box = std::min(kIconWidth / wide, iconHeight / tall);
                const float bottom = place.textTop - kIconGap;
                fusionui::styles::hudDraw::Shadowed([&] {
                    core::iconruns::DrawRuns(fo4::Canvas(), *reward.icon, 42 + box * wide / 2, bottom - box * tall / 2, box, ink, fo4::Stage);
                });
            }
            return place.textTop;
        }

        // The progress flyout shares the completion flyout's life (one challenge slot), so it holds for the rest.
        constexpr float kFlyoutIn = 0.3F, kFlyoutOut = 0.5F, kFlyoutHold = challenge::kLife - kFlyoutIn - kFlyoutOut;
    }

    float RewardLife(const Reward& reward) {
        return core::hud::ClipLife(SegmentsOf(reward, Described(reward)), kShow);
    }

    void RewardBanner(const Reward& reward, const Palette& palette, float alpha) {
        if (reward.age < 0 || reward.age > fusionui::fo76::hud::RewardLife(reward)) return;
        const float lift = core::hud::styles::Fo76BannerLift(fo4::hud::layout::CurrentFamily());
        const float kDrop76 =
            core::hud::styles::Fo76QuestBannerDrop(fusionui::styles::hudDraw::NoticeTop(0, core::hud::styles::NoticeGroup::Center)) - lift;
        const float f = core::hud::ClipFrame(SegmentsOf(reward, Described(reward)), reward.age, kShow);
        using namespace timelines;
        const float a = alpha;
        float descA = 0;
        const auto at = [&](std::span<const std::uint8_t> track) { return a * Track(track, f); };
        const auto ink = palette.hud;
        const auto description = [&](float top) {
            if (descA <= 0) return;
            // Description: 22 px #FFFFCB, centred, wrapping at 700.
            for (const auto& line : Wrap(reward.description, 22 * kCapEm, 700)) {
                Caps(960, top, 22 * kCapEm, line, Fade(Tint(kCream, palette), descA), false, Align::Center, 0.0F, kDrop);
                top += 27;
            }
        };
        switch (reward.kind) {
        case RewardKind::Legendary: {
            // Three tracks: header, bar with name and stars, description lines. The nested clips' own roll-ons are not replayed.
            Anchor(Edge::Left);
            namespace own = fusionui::styles::hudDraw;
            const float body = at(LegendaryClip::FanfareInternal), lines = at(LegendaryClip::FanfareDescription);
            constexpr float kHeader = 29, kNamePitch = 27, kLinePitch = 25, kGrantPitch = 22;
            const auto family = modern::theme::CurrentAppearance().family;
            const bool native = screens::detail::NativeGameStyle(), filled = family == modern::theme::Family::Fallout4;
            // The other styles take the same rows in their own font and shadow.
            const auto size = [](float cap) { return cap / kCapEm / 1.5F; };
            const bool framed = native && !filled, bold = framed && family != modern::theme::Family::Starfield;  // Starfield's bold is its thin title face
            const auto wrap = [&](const std::string& text, float cap, float width, bool heavy = false) {
                if (!native) return Wrap(text, cap, width);
                std::vector<std::string> rows;
                own::WrapLines(size(cap), width / 1.5F, fusionui::styles::frames::Caption(text), heavy, [&](std::string_view row) { rows.emplace_back(row); });
                return rows;
            };
            const auto put = [&](float x, float capTop, float cap, const std::string& text, ImU32 color, float spacing = 0, bool heavy = false) {
                if (!native) return Caps(x, capTop, cap, text, color, false, Align::Left, spacing, kDrop);
                own::Text(x / 1.5F, own::TextTop((capTop + cap / 2) / 1.5F, 0, size(cap), heavy), size(cap), text, color, Align::Left, heavy, 0, spacing / 1.5F);
            };
            const bool classic = family == modern::theme::Family::Fallout3 || family == modern::theme::Family::NewVegas;
            constexpr float kStarPitch = 34, kBoxRight = 410;
            const auto names = wrap(reward.title, 17, 400, bold);
            float name = 0;
            for (const auto& line : names) name = std::max(name, native ? own::TextWidth(size(17), line, bold) * 1.5F : CapsWidth(17, line));
            // Long text takes the bar's end and the stars along; a framed bar holds its stars, the others' stand at its end.
            const float past = std::max(0.0F, framed ? 42 + name + 20 + kStarPitch * static_cast<float>(reward.stars) + 12 - kBoxRight : name - 310);
            const float stars = past + (native ? 60.0F : 0.0F);  // clear of Fallout 4's bar, which has their colour
            std::vector<std::string> effects;
            for (const auto& line : reward.lines) effects.append_range(wrap(line, 14, 560));
            // What the item grants (a magazine's perk), with the effect lines.
            const auto grants = wrap(reward.description, 13, 560);
            const float bar = 39 + kNamePitch * static_cast<float>(std::max<std::size_t>(names.size(), 1) - 1);
            const float height = kHeader + bar + 10 + kLinePitch * static_cast<float>(effects.size()) + kGrantPitch * static_cast<float>(grants.size());
            const float head = FoundItemTop(reward, height, Fade(ink, body)), barTop = head + kHeader, starY = barTop + bar / 2 - 4;
            if (reward.stars > 0 && !framed) Icon("legendary.star", 448 + stars, starY - 0.5F, 96, IM_COL32(0, 0, 0, 255), body * 0.12F);
            own::Shadowed([&] {
                put(44, head, 16, reward.header, Fade(ink, at(LegendaryClip::NewAnim)), 4.5F);
                // Fallout 4's bar is its selection, black type on the HUD colour; the others' is their panel frame.
                if (framed) fusionui::styles::frames::Panel(24 / 1.5F, barTop / 1.5F, (kBoxRight + past - 24) / 1.5F, bar / 1.5F, Fade(ink, body));
                else FadeBar(0, 380 + past, 438 + past, barTop, barTop + bar, filled ? ink : kBlack, body);
                float top = barTop + 11;
                for (const auto& line : names) {
                    put(42, top, 17, line, Fade(filled ? kBlack : ink, body), 0, bold);
                    top += kNamePitch;
                }
                for (int i = 0; i < reward.stars; ++i) {
                    const float x = 396 + stars + 51.5F * static_cast<float>(i);
                    if (framed) {
                        // No drop shadow of its own in Fallout 3 / New Vegas: Shadowed already gives it their thin halo.
                        const auto star = Fade(ink, body);
                        icons::DrawGame(fo4::Canvas(), "legendary.star", fo4::Stage(kBoxRight + past - 12 - kStarPitch * (static_cast<float>(reward.stars - i) - 0.5F), barTop + bar / 2),
                                        fo4::Px(32), star | IM_COL32_A_MASK, static_cast<float>(star >> IM_COL32_A_SHIFT) / 255, !classic);
                    } else if (native) own::Icon("legendary.star", x / 1.5F, starY / 1.5F, 54 / 1.5F, Fade(ink, body));
                    else Icon("legendary.star", x, starY, 54, ink, body, kDrop);
                }
                top = barTop + bar + 10;
                for (const auto& line : effects) {
                    put(46, top, 14, line, Fade(ink, lines));
                    top += kLinePitch;
                }
                for (const auto& line : grants) {
                    put(46, top, 13, line, Fade(native ? ink : Tint(kCream, palette), lines));
                    top += kGrantPitch;
                }
            });
            break;
        }
        case RewardKind::Rewards: {
            // The type header, then up to six names staggered in (later rows reuse the sixth's track).
            Anchor(Edge::Center);
            Caps(960, 230 - lift, 19, reward.header, Fade(Tint(kGold, palette), at(RewardsClip::FanfareType)), true, Align::Center, 0.0F, kDrop);
            const std::span<const std::uint8_t> rows[] = {RewardsClip::FanfareName1, RewardsClip::FanfareName2, RewardsClip::FanfareName3,
                                                          RewardsClip::FanfareName4, RewardsClip::FanfareName5, RewardsClip::FanfareName6};
            float top = 256 - lift;
            for (std::size_t i = 0; i < reward.lines.size(); ++i) {
                Caps(960, top, 17, reward.lines[i], Fade(ink, at(rows[std::min<std::size_t>(i, 5)])), true, Align::Center, 0.0F, kDrop);
                top += 26.4F;
            }
            // What the item grants (a magazine's perk), in the description's cream, with the last row.
            const float grantA = at(rows[std::min<std::size_t>(reward.lines.size(), 5)]);
            for (const auto& line : Wrap(reward.description, 13, 620)) {
                Caps(960, top + 4, 13, line, Fade(Tint(kCream, palette), grantA), false, Align::Center, 0.0F, kDrop);
                top += 22;
            }
            break;
        }
        case RewardKind::QuestStarted:
            // Title 26 #F5CB5B, name 42, then the description. The title goes at frame 132 and the description takes its place at
            // 134; the name and the Vault Boy stay to the roll-off.
            Anchor(Edge::Center);
            descA = at(QuestStartedClip::Desc);
            Caps(960, 153 + kDrop76, 19, reward.header, Fade(Tint(kGold, palette), at(QuestStartedClip::Title)), true, Align::Center, 0.0F, kDrop);
            Caps(960, 183 + kDrop76, 31, reward.title, Fade(Tint(kCream, palette), at(QuestStartedClip::Name)), true, Align::Center, 0.0F,
                 kDrop);
            description(186 + kDrop76);
            // No Vault Boy here: the quest's own animated one plays in FO4's notification.
            if (!reward.prompt.empty())
                Caps(960, 590, 20 * kCapEm, reward.prompt, Fade(Tint(kCream, palette), at(QuestStartedClip::Name)), false, Align::Center, 0.0F, kDrop);
            break;
        case RewardKind::EventCompleted:
        case RewardKind::QuestCompleted:
            // Type header, name bold 42 in #F5CB5B, then the description. With a description all three rise and fall together.
            Anchor(Edge::Center);
            descA = at(QuestCompletedClip::FanfareDescription);
            Caps(960, 145 + kDrop76, 18, reward.header, Fade(ink, at(QuestCompletedClip::FanfareType)), true, Align::Center, 0.0F, kDrop);
            Caps(960, 176 + kDrop76, 30, reward.title, Fade(reward.kind == RewardKind::QuestCompleted ? Tint(kGold, palette) : ink, at(QuestCompletedClip::FanfareName)), true,
                 Align::Center, 0.0F, kDrop);
            description(180 + kDrop76);
            break;
        case RewardKind::Discovered:
            Anchor(Edge::Center);
            Caps(960, 710, 21, reward.header, Fade(Tint(kGold, palette), at(DiscoveredClip::Title)), false, Align::Center, 0.0F, kDrop);
            Caps(960, 750, 36, reward.title, Fade(ink, at(DiscoveredClip::Area)), true, Align::Center, 0.0F, kDrop);
            break;
        }
    }

    void CurrencyFlyout(const CurrencyUpdate& update, float alpha) {
        Anchor(Edge::Center);
        const auto pose = core::hud::CurrencyFlyoutPose(update.age);
        // The pack's currency art is full colour (drawn untinted); a mask icon takes the gold. icons::Draw's own shadow
        // is the hard copy, as shadow taps would tint full-colour art.
        constexpr float kIconY = 726.4F;
        if (pose.iconAlpha > 0) {
            const auto own = styles::currency::g_ownColors ? styles::currency::ColorsOf(update.icon) : std::nullopt;
            const auto layers = own ? styles::currency::LayersOf(*own, styles::currency::SolidDisc(update.icon)) : styles::currency::Layers{0, Tint(kGold), 0};
            const float size = 52 * pose.iconScale, a = alpha * pose.iconAlpha;
            if (layers.radius > 0) fo4::Canvas()->AddCircleFilled(fo4::Stage(901, kIconY), fo4::Px(size * layers.radius), Fade(layers.disc, a));
            icons::Draw(fo4::Canvas(), update.icon, fo4::Stage(901, kIconY), fo4::Px(size), layers.mask, a, true);
        }
        // Total: 57 px #F5CB5B, left at 939.2; it rolls from `before` to `before + change`. Roboto Condensed Bold stands in for
        // the commercial script face, its caps centred on the icon.
        const int total = update.before + static_cast<int>(static_cast<float>(update.change) * pose.roll);
        const float totalTop = kIconY - 57 * kCapEm / 2;
        if (pose.totalAlpha > 0)
            Caps(939.2F + pose.totalDx, totalTop, 57 * kCapEm, std::to_string(total), Fade(Tint(kGold), alpha * pose.totalAlpha), true, Align::Left, 0.0F, kDrop);
        // Sign and change: 41 px #FFFFCB, 49 under the total.
        if (pose.changeAlpha > 0 && update.change != 0) {
            const float top = totalTop + 49 + pose.changeDy, a = alpha * pose.changeAlpha;
            Caps(932.9F, top, 41 * kCapEm, update.change > 0 ? "+" : "-", Fade(Tint(kCream), a), true, Align::Left, 0.0F, kDrop);
            Caps(960.7F, top, 41 * kCapEm, std::to_string(std::abs(update.change)), Fade(Tint(kCream), a), true, Align::Left, 0.0F, kDrop);
        }
    }

    float ChallengeFlyoutLife() { return challenge::kLife; }

    void ChallengeUpdate(const ChallengeProgress& progress, float alpha) {
        Anchor(Edge::Left);
        const float a = alpha * Envelope(progress.age, kFlyoutIn, kFlyoutHold, kFlyoutOut);
        if (a <= 0) return;
        const float dx = -120.0F * (1.0F - EaseOut(progress.age / kFlyoutIn));
        FadeBar(0, 560 + dx, 700 + dx, 547, 603, kFlyoutBar, a);
        Caps(68 + dx, 568, 17, progress.text, Fade(Tint(IM_COL32(244, 202, 91, 255)), a), false, Align::Left, 0.0F, kDrop);
        Caps(578 + dx, 560, 28, std::format("{}/{}", progress.current, progress.total), Fade(Tint(kCream), a), true, Align::Right, 0.0F, kDrop);
    }

    void ChallengeComplete(const ChallengeDone& done, float alpha) {
        Anchor(Edge::Left);
        if (done.age < 0 || done.age > challenge::kLife || alpha <= 0) return;
        using namespace challenge;
        const float f = challenge::Frame(done.age);
        const float blade = At(kBladeDx, f), iconScale = At(kIconScale, f), countScale = At(kCountScale, f);
        const float iconA = alpha * At(kIconAlpha, f), countA = alpha * At(kCountAlpha, f);
        const auto pop = [](float x, float top, float cap, std::string_view text, ImU32 color, float scale, Fx fx) {
            const float w = CapsWidth(cap, text, true);
            Caps(x + w * (1 - scale) / 2, top + cap * (1 - scale) / 2, cap * scale, text, color, true, Align::Left, 0.0F, fx);
        };
        FadeBar(0, 320 + blade, 700 + blade, 634, 737, kFlyoutBar, alpha * At(kBladeAlpha, f));
        Caps(68 + At(kHeaderDx, f), 663, 22, done.header, Fade(Tint(IM_COL32(244, 202, 91, 255)), alpha * At(kHeaderAlpha, f)), true,
             Align::Left, 0.0F, kDrop);
        Caps(69, 697 + At(kTextDy, f), 17, done.text, Fade(Tint(kCream), alpha * At(kTextAlpha, f)), false, Align::Left, 0.0F, kDrop);
        if (done.rewardImage) {
            const float hw = 33.5F * iconScale, hh = 43.5F * iconScale;
            fo4::Canvas()->AddImage(done.rewardImage, fo4::Stage(595.5F - hw, 685.5F - hh), fo4::Stage(595.5F + hw, 685.5F + hh), {0, 0},
                                    {1, 1}, Fade(IM_COL32_WHITE, iconA));
        } else if (!done.rewardIcon.empty()) {
            // Centred where the reward picture sits, so it clears the count at 668.
            const auto own = styles::currency::g_ownColors ? styles::currency::ColorsOf(done.rewardIcon) : std::nullopt;
            const auto layers = own ? styles::currency::LayersOf(*own, styles::currency::SolidDisc(done.rewardIcon)) : styles::currency::Layers{0, Tint(kGold), 0};
            const float size = 64 * iconScale;
            if (layers.radius > 0) fo4::Canvas()->AddCircleFilled(fo4::Stage(595.5F, 685.5F), fo4::Px(size * layers.radius), Fade(layers.disc, iconA));
            icons::Draw(fo4::Canvas(), done.rewardIcon, fo4::Stage(595.5F, 685.5F), fo4::Px(size), layers.mask, iconA, true);
            if (countA > 0) pop(668, 671, 30, done.rewardValue, Fade(Tint(kCream), countA), countScale, kDrop);
        } else {
            pop(545, 659, 55, done.rewardLabel, Fade(Tint(kCream), iconA), iconScale, {});  // the big "XP" carries no shadow
            if (countA > 0) pop(668, 671, 30, done.rewardValue, Fade(Tint(kCream), countA), countScale, kDrop);
        }
    }

    void TeamRows(std::span<const TeamMember> team, const Palette& palette, float alpha, const TeamLook& look) {
        Anchor(Edge::Left);
        auto* list = fo4::Canvas();
        // The first glyph's left side bearing in stage units (fo4::Text's font and em), so names and subtitles start
        // their ink on the bar's fill edge.
        const auto bearing = [](float capHeight, std::string_view text) {
            if (text.empty()) return 0.0F;
            unsigned int c = 0;
            ImTextCharFromUtf8(&c, text.data(), text.data() + text.size());
            const auto& fonts = common::CurrentFonts();
            ImFont* font = fonts.regular ? fonts.regular : ImGui::GetFont();
            const ImFontGlyph* glyph = font->GetFontBaked(fo4::Px(capHeight / kCapEm * 2400.0F / 2048.0F))->FindGlyph(static_cast<ImWchar>(c));
            return glyph ? glyph->X0 / fo4::Px(1) : 0.0F;
        };
        const bool pictures = look.portrait > 0, compact = look.compact && pictures;
        const auto grid = fusionhud::teamlayout::Fit(team.size(), 862 - 90, look.portrait, 20, compact ? 32.0F : 76.0F);
        const float side = grid.side;
        const float barWidth = grid.columns > 1 ? 202.0F : 165.0F;
        const float stride = compact ? side + (look.weapon ? 104 : 32) : (pictures ? side + 29 : 98) + barWidth + (look.weapon ? 74 : 0) + 26;
        const float rounding = look.shape == TeamLook::Shape::Circle ? side / 2 : look.shape == TeamLook::Shape::Rounded ? side * 0.15F : 0.0F;
        // Leader icon (r 11.1 at 0.713) and meter: #181C1D at 66 %.
        const bool dark = theme::DarkBackers(theme::Scheme());
        constexpr ImU32 kPartyBacker = IM_COL32(0x18, 0x1C, 0x1D, 168);
        for (std::size_t i = 0; i < team.size(); ++i) {
            const auto& member = team[i];
            const float offset = grid.Column(i) * stride, top = 862 - grid.pitch - grid.AboveBottom(i);
            const auto color = member.downed ? WarningInk(palette) : uicolors::Color(uicolors::Role::Friendly, palette.hud);
            const float health = std::clamp(member.health, 0.0F, 1.0F), rads = std::clamp(member.rads, 0.0F, 1.0F - health);
            const float px0 = offset + (compact && look.shape == TeamLook::Shape::Circle ? 79.0F : 73.0F), py0 = top, px1 = px0 + side, py1 = top + side;
            const auto status = [&](float cx, float cy, float size) {
                if (member.status == TeamMember::Status::None) return;
                Filtered(kDrop, Fade(color, alpha), [&](float dx, float dy, ImU32 c) {
                    fusionui::screens::hud::TeamStatusIcon(
                        list, [&](float x, float y) { return fo4::Stage(x + dx + GroupShift().x, y + dy + GroupShift().y); }, cx, cy, size, c,
                        static_cast<int>(member.status));
                });
            };
            if (pictures) {
                // Without a tile the shadow is the portrait's own cut-out, so "none" leaves no square behind it.
                if (look.shadow && (look.background || member.portrait))
                    ShadowLayers(kShadow, look.background ? alpha * look.backgroundOpacity : alpha, [&](ImVec2 o, ImU32 c) {
                        const ImVec2 a{fo4::Stage(px0, py0).x + o.x, fo4::Stage(px0, py0).y + o.y}, b{fo4::Stage(px1, py1).x + o.x, fo4::Stage(px1, py1).y + o.y};
                        if (look.background) list->AddRectFilled(a, b, c, fo4::Px(rounding));
                        else list->AddImageRounded(member.portrait, a, b, {0, 0}, {1, 1}, c, fo4::Px(rounding));
                    });
                if (look.background) list->AddRectFilled(fo4::Stage(px0, py0), fo4::Stage(px1, py1), Fade(look.background, alpha * look.backgroundOpacity), fo4::Px(rounding));
                if (member.portrait)
                    list->AddImageRounded(member.portrait, fo4::Stage(px0, py0), fo4::Stage(px1, py1), {0, 0}, {1, 1},
                                          Fade(look.tint ? color | IM_COL32_A_MASK : IM_COL32_WHITE, alpha), fo4::Px(rounding));
                else Icon(member.downed ? "hud.revive" : "compass.teammate", (px0 + px1) / 2, (py0 + py1) / 2, side * 0.7F, color, alpha, kDrop);
                // Soft: outlines stepping outward, each fainter, instead of one hard line.
                if (look.border)
                    for (int k = 0, layers = look.softBorder ? 4 : 1; k < layers; ++k) {
                        const float out = 1.5F * static_cast<float>(k);
                        list->AddRect(fo4::Stage(px0 - out, py0 - out), fo4::Stage(px1 + out, py1 + out),
                                      Fade(color, alpha * (look.softBorder ? 0.75F * (1 - k / 4.0F) : 1)), fo4::Px(rounding + out), 0, fo4::Px(2));
                    }
            }
            if (compact) {
                if (look.shape == TeamLook::Shape::Circle) {
                    constexpr float kTau = 6.2831853F;
                    const auto center = fo4::Stage((px0 + px1) / 2, (py0 + py1) / 2);
                    const float r = fo4::Px(side / 2 + 4);
                    list->AddCircle(center, r, Fade(kTrack, alpha), 0, fo4::Px(4));
                    if (health > 0) {
                        list->PathArcTo(center, r, -kTau / 4, -kTau / 4 + kTau * health, 48);
                        list->PathStroke(Fade(color, alpha), 0, fo4::Px(4));
                    }
                    if (rads > 0) {
                        list->PathArcTo(center, r, -kTau / 4 - kTau * rads, -kTau / 4, 24);
                        list->PathStroke(Fade(RadsInk(palette), alpha), 0, fo4::Px(4));
                    }
                } else {
                    Panel(px1 + 6, py0, px1 + 12, py1, Fade(kTrack, alpha), Fade(kBlack, alpha));
                    const float inner = side - 2;
                    if (health > 0) Box(px1 + 7, py1 - 1 - inner * health, px1 + 11, py1 - 1, Fade(color, alpha));
                    if (rads > 0) Box(px1 + 7, py0 + 1, px1 + 11, py0 + 1 + inner * rads, Fade(RadsInk(palette), alpha));
                }
                if (look.weapon && !member.weapon.empty())
                    ConditionArt(member.weapon, 1, px1 + 20, (py0 + py1) / 2 - 12, px1 + 84, (py0 + py1) / 2 + 12, color, alpha, kDrop);
                status(px0 + 8, py1 - 8, 12);
                continue;
            }
            // Name, bar and subtitle stand centred on the portrait's height (the block spans ty + 4 to + 31, + 46 with a
            // subtitle or counts, each + 5 with the AP bar).
            const bool ap = member.ap >= 0, counts = member.stimpaks >= 0 || member.grenades >= 0;
            const float apShift = ap ? 5.0F : 0.0F;
            const float block = (member.subtitle.empty() && !counts ? 27.0F : 42.0F) + apShift;
            const float ty = top + (pictures ? std::max(0.0F, (side - block) / 2) - 4 : 0.0F);
            const float textX = pictures ? px1 + 25 : offset + 171, iconX = textX - 14;  // the link icon, 6 before the text
            if (member.leader) {
                list->AddCircleFilled(fo4::Stage(iconX, ty + 10.5F), fo4::Px(dark ? 7.9F : 9.0F), Fade(dark ? kPartyBacker : IM_COL32(10, 12, 12, 255), alpha));
                Icon("legendary.star", iconX, ty + 10.5F, 12, color, alpha, kDrop);
            } else {
                Icon("hud.team.link", iconX, ty + 10.5F, 16, color, alpha, kDrop);
            }
            status(iconX, ty + 33, 14);
            const auto title = member.downed ? color : Tint(kGold, palette);
            const auto level = member.level >= 0 ? std::format("[{}]", member.level) : std::string{};
            const float levelWidth = level.empty() ? 0 : CapsWidth(15, level) + 6;
            const float badges = 8 + levelWidth + (member.levelUp ? 21 : 0) + (member.voice != TeamMember::Voice::None ? 16 : 0);
            const auto name = grid.columns > 1 ? Ellipsize(member.name, 15, barWidth - badges) : member.name;
            Caps(textX - bearing(15, name), ty + 4, 15, name, Fade(title, alpha), false, Align::Left, 0.0F, kDrop);
            float x = textX + CapsWidth(15, name) + 8;
            if (member.level >= 0) {
                Caps(x, ty + 4, 15, level, Fade(title, alpha), false, Align::Left, 0.0F, kDrop);
                x += levelWidth;
                if (member.levelUp) {
                    Box(x, ty + 3, x + 15, ty + 18, Fade(color, alpha));
                    Caps(x + 7.5F, ty + 6, 10, "+", Fade(kInk, alpha), true, Align::Center);
                    x += 21;
                }
            }
            static constexpr const char* kVoice[] = {"", "hud.voice.mic", "hud.voice.speaking", "hud.voice.muted", "hud.voice.channel"};
            if (member.voice != TeamMember::Voice::None) Icon(kVoice[static_cast<int>(member.voice)], x + 8, ty + 10.5F, 16, color, alpha, kDrop);
            // Built like the HP meter: a track with a black outline and a rimmed fill inside, no blurred shadow.
            const float barX0 = textX - 2, barX1 = barX0 + barWidth, inner0 = barX0 + 2, inner = barX1 - 2 - inner0;
            Panel(barX0, ty + 23, barX1, ty + 31, Fade(kTrack, alpha), Fade(kBlack, alpha));
            if (health > 0) Fill(inner0, ty + 25, inner0 + inner * health, ty + 29, color, alpha);
            if (rads > 0) Fill(inner0 + inner * (1 - rads), ty + 25, inner0 + inner, ty + 29, RadsInk(palette), alpha);
            if (ap) {
                Panel(barX0, ty + 32, barX1, ty + 37, Fade(kTrack, alpha), Fade(kBlack, alpha));
                if (member.ap > 0) Fill(inner0, ty + 33.5F, inner0 + inner * member.ap, ty + 35.5F, color, alpha);
            }
            const float subY = ty + 35 + apShift;
            float right = barX1;
            const auto count = [&](std::string_view icon, int n) {
                if (n < 0) return;
                const auto text = std::to_string(n);
                Caps(right, subY, 10.5F, text, Fade(color, alpha), false, Align::Right, 0.0F, kDrop);
                right -= CapsWidth(10.5F, text) + 9;
                Icon(icon, right, subY + 5.25F, 14, color, alpha, kDrop);
                right -= 7 + 8;
            };
            count("hud.explosive.grenade", member.grenades);
            count("item.type.stimpak", member.stimpaks);
            const float subWidth = (counts ? right - textX : stride - (textX - px0)) - 16;
            const auto subtitle = grid.columns > 1 || counts ? Ellipsize(member.subtitle, 10.5F, subWidth) : member.subtitle;
            Caps(textX - bearing(10.5F, subtitle), subY, 10.5F, subtitle, Fade(color, alpha), false, Align::Left, 0.0F, kDrop);
            if (look.weapon && !member.weapon.empty()) ConditionArt(member.weapon, 1, barX1 + 10, ty + 6, barX1 + 74, ty + 30, color, alpha, kDrop);
        }
    }

    void RevivePrompt(const Revive& revive, float alpha) {
        Anchor(Edge::Center);
        Caps(960, 710, 22, Upper(revive.title), Fade(Tint(kCream), alpha), true, Align::Center, 0.0F, kDrop);
        Caps(960, 760, 22, std::format("{}s", revive.seconds), Fade(Tint(kCream), alpha), true, Align::Center, 0.0F, kDrop);
        Caps(960, 812, 16, revive.hint, Fade(Tint(IM_COL32(211, 214, 173, 255)), alpha), false, Align::Center, 0.0F, kDrop);
        if (revive.hold > 0) Meter(880, 840, 1040, 851, revive.hold, Tint(kCream), alpha);
    }

    float StatsCard(float left, float top, float right, std::span<const fusionhud::hovercard::Stat> rows, float condition, float threshold, ImU32 ink, float alpha) {
        constexpr float kLine = 28;
        const int lines = static_cast<int>(rows.size()) + (condition >= 0);
        const float bottom = top + 8 + kLine * static_cast<float>(lines);
        LootPanel(left, top, right, bottom, alpha);
        const auto hud = Fade(ink, alpha);
        float line = top + 10;
        for (const auto& row : rows) {
            const float taken = CapsWidth(15, row.value, true) + (row.icon.empty() ? 8.0F : 30.0F);
            Caps(left + 14, line + 2, 15, Ellipsize(Upper(row.label), 15, right - left - 28 - taken), hud, false, Align::Left, 0.0F, kDrop);
            Caps(right - 14, line + 2, 15, row.value, hud, true, Align::Right, 0.0F, kDrop);
            if (!std::string_view(row.icon).empty()) Icon(row.icon, right - 26 - CapsWidth(15, row.value, true), line + 9, 18, ink, alpha, kDrop);
            line += kLine;
        }
        if (condition >= 0) {
            Caps(left + 14, line + 2, 15, fusionhud::i18n::Text("$FusionHUD_ConditionCaps", "CONDITION"), hud, false, Align::Left, 0.0F, kDrop);
            Panel(right - 104, line + 4, right - 14, line + 14, 0, hud);
            LootConditionBar(right - 102, line + 6, 86, condition, threshold, hud);
        }
        return bottom;
    }

    void QuickLootPanel(const QuickLoot& loot, const Palette& palette, float alpha) {
        Anchor(Edge::Center);
        constexpr float kRight = 1423, kTop = 398, kBottom = 666, kFooter = 635, kPitch = 45;
        const bool under = loot.components == LootComponents::Below;
        const float taller = under ? fusionhud::quicklootplace::kFo76Under : 0.0F;
        const auto [left, top, pitch, up, pageRows] = fusionhud::quicklootplace::Of(core::hudlayout::Family::Fo76, {loot.pageRows, under, loot.iconScale});
        const int page = std::max(5, pageRows);
        const int tall = !loot.fit ? page : std::clamp(static_cast<int>(loot.rows.size()), 1, pageRows);
        const float down = pitch * static_cast<float>(std::max(0, pageRows - 5) - (page - tall)) - up + 5 * taller;
        constexpr float kRowCap = 21.3F;  // font 20 at 1.5
        constexpr float kColumn = 64, kColumnCap = 15, kIcon = 30;
        // #FFFFCB body text, #F5CB5B header.
        // Stealing: the whole box in the hostile colour, where a scheme's own inks would stay.
        const auto tint = [&](ImU32 color) {
            return loot.crime ? (WarningInk(palette) & ~IM_COL32_A_MASK) | (color & IM_COL32_A_MASK) : Tint(color, palette);
        };
        const auto cream = tint(kCream), hud = Fade(cream, alpha);
        const auto scheme = theme::Scheme();
        const bool values = std::ranges::any_of(loot.rows, [](const LootRow& r) { return r.weight >= 0 || r.value >= 0; });
        std::vector<std::size_t> kinds;
        for (const std::size_t kind : {2u, 1u, 0u})
            if (values && loot.columns[kind]) kinds.push_back(kind);
        const bool cnd = values && std::ranges::any_of(loot.rows, [](const LootRow& r) { return r.condition >= 0; });
        const int count = static_cast<int>(kinds.size()) + cnd;
        const bool columns = count > 0;
        const float wide = kColumn * static_cast<float>(count), panelRight = kRight + wide, columnsRight = 1405 + wide;
        const float mark = loot.chilled ? 26.0F : 0.0F;
        const auto title = fusionhud::quicklootlayout::FitTitle(Upper(loot.title), (columns ? columnsRight - wide - 8 : kRight) - 1033 - mark,
                                                                [&](std::string_view text, float scale) { return CapsWidth(kRowCap * scale, text, true); });
        // A smaller title keeps its baseline; a second line goes above it.
        const float titleCap = kRowCap * title.scale, lastTop = top + kRowCap - titleCap;
        for (std::size_t i = 0; i < title.lines.size(); ++i)
            Caps(1033, lastTop - (titleCap + 7) * static_cast<float>(title.lines.size() - 1 - i), titleCap, title.lines[i], Fade(tint(kGold), alpha), true,
                 Align::Left, 0.0F, kDrop);
        if (loot.chilled)
            Icon("damage.cold", 1033 + CapsWidth(titleCap, title.lines.back(), true) + 16, lastTop + titleCap / 2, 20, tint(kGold), alpha, kDrop);
        if (columns) {
            const std::array<std::string, 3> stock{fusionhud::i18n::Text("$ItemInfo_WT", "WT"), fusionhud::i18n::Text("$ItemInfo_VAL", "VAL"), "V/W"};
            for (int c = 0; c < count; ++c) {
                const auto kind = static_cast<std::size_t>(c) < kinds.size() ? kinds[static_cast<std::size_t>(c)] : 3;
                const auto heading = kind == 3 ? fusionhud::i18n::Text("$ItemInfo_CND", "CND") : !loot.headings[kind].empty() ? loot.headings[kind] : stock[kind];
                Caps(columnsRight - kColumn * static_cast<float>(c), 380 - up, 12, heading, hud, true, Align::Right, 0.0F, kDrop);
                if (loot.dividers) {
                    const float line = columnsRight - kColumn * static_cast<float>(c + 1) + 8;
                    const auto rows = static_cast<float>(std::min(loot.rows.size(), static_cast<std::size_t>(pageRows)));
                    Box(line, 378 - up, line + 1, kTop - up + 8 + pitch * rows, Fade(cream, alpha * 0.25F));
                }
            }
        }
        if (loot.framed) {
            LootPanel(left, kTop - up, panelRight, kBottom + down, alpha);
            if (loot.crime) Panel(left, kTop - up, panelRight, kBottom + down, 0, hud);
            Box(left + 1, kFooter + down, panelRight - 1, kBottom + down - 1, Fade(modern::theme::SchemeFill(theme::SchemeLook(scheme, theme::LootFooter, IM_COL32(0, 8, 12, 40))), alpha));
        }
        auto* list = fo4::Canvas();
        const int first = std::max(0, std::min(loot.selected - pageRows + 1, static_cast<int>(loot.rows.size()) - pageRows));
        for (int i = first, row = 0; i < static_cast<int>(loot.rows.size()) && row < pageRows; ++i, ++row) {
            const auto& item = loot.rows[static_cast<std::size_t>(i)];
            const float rowTop = kTop - up + 8 + pitch * static_cast<float>(row), rowEnd = rowTop + 42 + taller, y = rowTop + taller / 2;
            const bool selected = i == loot.selected;
            if (selected) {
                // Selection: #F6D26B at 25% over an opaque radial #F9E18C -> #F5CB5B, with a #F5CB5B glow of blur 8. HUD Color keeps
                // its translucent left-to-right band.
                for (float g = 4; g >= 1; --g) Box(1026 - g, rowTop - g, 1414 + wide + g, rowEnd + g, Fade(loot.crime ? tint(kGold) : Tint(kGold), alpha * 0.05F));
                if (theme::DarkBackers(scheme)) {
                    RadialRect(1026, rowTop, 1415 + wide, rowEnd + 1, Fade(tint(theme::GoldLight), alpha), Fade(tint(kGold), alpha));
                } else {
                    const auto band = loot.crime ? palette.hud : uicolors::Color(uicolors::Role::Highlight, palette.hud);
                    const auto strong = Fade(band, alpha * 0.55F), weak = Fade(band, alpha * 0.25F);
                    list->AddRectFilledMultiColor(fo4::Stage(1026, rowTop), fo4::Stage(1415 + wide, rowEnd + 1), strong, weak, weak, strong);
                }
                Box(1026, rowTop, 1414 + wide, rowEnd, Fade(tint(IM_COL32(246, 210, 107, 63)), alpha));
            }
            const ImU32 dark = theme::SchemeLook(scheme, theme::DarkOnGold, IM_COL32(8, 10, 12, 255));
            const auto ink = selected ? Fade(loot.crime ? dark : uicolors::OnHighlight(dark), alpha) : hud;
            const auto iconTint = selected ? loot.crime ? IM_COL32(8, 10, 12, 255) : uicolors::OnHighlight(IM_COL32(8, 10, 12, 255)) : palette.hud;
            // Dark text on the bright selection bar takes no glow; a black glow there smears it.
            const Fx fx = selected ? Fx{} : kDrop;
            float right = columnsRight;
            if (item.rarity) {
                Box(right - 5, y + 13, right, y + 29, Fade(item.rarity, alpha));
                right -= 12;
            }
            if (columns) {
                for (std::size_t c = 0; c < kinds.size(); ++c) {
                    const auto text = kinds[c] == 2   ? core::inventory::ValuePerWeight(item.value, item.weight)
                                      : kinds[c] == 1 ? (item.value >= 0 ? std::to_string(item.value) : "--")
                                                      : (item.weight >= 0 ? core::inventory::FormatNumber(item.weight, 2) : "--");
                    Caps(right - kColumn * static_cast<float>(c), y + 13, kColumnCap, text, ink, false, Align::Right, 0.0F, fx);
                }
                if (cnd && item.condition >= 0) {
                    const float x1 = right - kColumn * static_cast<float>(kinds.size()), x0 = x1 - 48;
                    Panel(x0, y + 16, x1, y + 26, 0, ink);
                    LootConditionBar(x0 + 2, y + 18, 44, item.condition, item.conditionThreshold, ink);
                }
                right -= wide + 8;
            }
            if (!columns && item.condition >= 0) {
                Panel(right - 90, y + 16, right, y + 26, 0, ink);
                LootConditionBar(right - 88, y + 18, 86, item.condition, item.conditionThreshold, ink);
                right -= 100;
            }
            std::vector<std::pair<const char*, float>> flags;
            if (item.favorite) flags.push_back({"item.favorite", 20.0F});
            for (int s = 0; s < item.stars; ++s) flags.push_back({"legendary.star", 18.0F});
            if (item.setBonus) flags.push_back({"item.setbonus", 20.0F});
            if (item.quest) flags.push_back({"item.quest", 18.0F});
            if (item.tagged) flags.push_back({"item.tagged", 20.0F});
            if (item.locked) flags.push_back({"item.locked", 18.0F});
            const bool icon = !item.runs.empty() || !item.icon.empty();
            if (item.radBadge && !icon) flags.push_back({"damage.radiation", 18.0F});
            float flagsWidth = item.better ? 14.0F : 0.0F;
            for (const auto& flag : flags) flagsWidth += flag.second + 2;
            if (item.favorite && !item.favoriteKey.empty()) flagsWidth += CapsWidth(14, item.favoriteKey, true) + 2;
            const auto text = item.count > 1 ? std::format("{} ({})", item.text, item.count) : item.text;
            float x = 1039;
            // The rows keep their height: a larger icon stops at it.
            const float iconSize = std::min(kIcon * loot.iconScale, kPitch - 3), iconX = x + std::max(kIcon, iconSize) / 2;
            if (!item.runs.empty()) {
                core::iconruns::DrawRuns(list, item.runs, iconX + GroupShift().x, y + 21 + GroupShift().y, iconSize,
                                         Fade(item.tint && !selected ? item.tint : iconTint, alpha), fo4::Stage);
            } else if (!item.icon.empty()) {
                Icon(item.icon, iconX, y + 21, iconSize * 0.8F, item.tint && !selected ? item.tint : iconTint, alpha, fx);
            }
            if (icon && item.radBadge) {
                const float mark = std::max(12.0F, iconSize * 0.5F), cx = iconX + iconSize / 2 - mark / 2, cy = y + 21 + iconSize / 2 - mark / 2;
                list->AddCircleFilled(fo4::Stage(cx, cy), fo4::Px(mark * 0.62F), Fade(IM_COL32(0, 0, 0, 170), alpha));
                Icon("damage.radiation", cx, cy, mark, item.radBadge, alpha);
            }
            if (icon) x += std::max(kIcon, iconSize) + 6;
            const auto shown = Ellipsize(text, kRowCap, right - x - flagsWidth - 4);
            const auto parts = [&](float cap, float room) {
                return fusionhud::hovercard::Joined(item.components, room, [&](const std::string& t) { return CapsWidth(cap, t); });
            };
            const auto below = under ? parts(12, right - x - 4) : std::string{};
            const float nameTop = below.empty() ? y + 10 : rowTop + 6, flagY = nameTop + kRowCap / 2;
            if (!below.empty()) Caps(x, rowTop + 34, 12, below, ink, false, Align::Left, 0.0F, fx);
            Caps(x, nameTop, kRowCap, shown, ink, false, Align::Left, 0.0F, fx);
            x += CapsWidth(kRowCap, shown) + 4;
            for (const auto& [key, size] : flags) {
                Icon(key, x + size / 2, flagY, size, std::string_view(key) == "damage.radiation" ? item.radBadge : iconTint, alpha, fx);
                x += size + 2;
                if (std::string_view(key) == "item.favorite" && !item.favoriteKey.empty()) {
                    Caps(x, flagY - 7, 14, item.favoriteKey, ink, true, Align::Left, 0.0F, fx);
                    x += CapsWidth(14, item.favoriteKey, true) + 2;
                }
            }
            if (item.better) {
                Caps(x, flagY - 7, 14, "+", ink, true, Align::Left, 0.0F, fx);
                x += 14;
            }
            if (loot.components == LootComponents::Inline)
                Caps(x + 8, y + 14, 13, parts(13, right - x - 12), ink, false, Align::Left, 0.0F, fx);
        }
        if (loot.framed) Icon("item.weight", 1035.5F, 650 + down, 18, cream, alpha, kDrop);
        Caps(1052, 643 + down, 16, loot.weight, hud, true, Align::Left, 0.0F, kDrop);
        if (loot.searching || !loot.search.empty()) {
            const auto query = loot.search + (loot.searching ? "_" : "");
            const auto search = std::vformat(fusionhud::i18n::Text("$FusionHUD_SearchQuery", "SEARCH: {}"), std::make_format_args(query));
            Caps(panelRight - 12, 643 + down, 16, Ellipsize(search, 16, (panelRight - left) / 2), hud, true, Align::Right, 0.0F, kDrop);
        }
        constexpr float kKeyGap = 6;
        float width = 0;
        for (const auto& hint : loot.hints) width += KeyCapsWidth(18, hint.key, hint.pad) + kKeyGap + CapsWidth(18, Upper(hint.label), true) + 26;
        float x = (left + panelRight) / 2 - (width - 26) / 2;
        const auto hintInk = loot.crime ? Fade(WarningInk(palette), alpha) : hud;
        for (const auto& hint : loot.hints) {
            KeyCaps(x, 686 + down, 18, hint.key, hint.pad, hintInk, Align::Left, kDrop);
            x += KeyCapsWidth(18, hint.key, hint.pad) + kKeyGap;
            Caps(x, 686 + down, 18, Upper(hint.label), hintInk, true, Align::Left, 0.0F, kDrop);
            x += CapsWidth(18, Upper(hint.label), true) + 26;
        }
        if (loot.selected < 0 || loot.selected >= static_cast<int>(loot.rows.size())) return;
        const auto& chosen = loot.rows[static_cast<std::size_t>(loot.selected)];
        auto facts = fusionhud::hovercard::FactsOf(chosen, loot.valuePerWeight);
        if (loot.components == LootComponents::Selected) facts.components = chosen.components;
        const auto rows = fusionhud::hovercard::Rows(loot.statsCard, facts, loot.cardRows);
        const float condition = loot.statsCard ? chosen.condition : -1.0F;
        if (!rows.empty() || condition >= 0) StatsCard(left, 716 + down, panelRight, rows, condition, chosen.conditionThreshold, cream, alpha);
    }

    void ItemHoverDetails(const ItemHover& item, const Palette& palette, float alpha) {
        Anchor(Edge::Center);
        const ImU32 kName = item.crime ? WarningInk(palette) : Tint(kGold, palette), kBody = item.crime ? WarningInk(palette) : Tint(kCream, palette);
        constexpr float kScale = 20.5F / 16.0F, kTitle = 20.5F, kIcon = 24 * kScale;
        const float dx = item.icon.empty() && item.runs.empty() ? 52.0F : 42.0F + kIcon, top = 540 - kTitle / 2, iconX = 962 + dx - kIcon / 2 - 3.5F;
        const auto below = [&](float offset) { return top + offset * kScale; };  // offsets from the name's top, at a 16 cap
        const ImU32 iconInk = item.tint && !item.crime ? item.tint : kName;
        if (!item.runs.empty())
            core::iconruns::DrawRuns(fo4::Canvas(), item.runs, iconX, below(3.5F), kIcon, Fade(iconInk, alpha), fo4::Stage);
        else if (!item.icon.empty()) Icon(item.icon, iconX, below(3.5F), kIcon, iconInk, alpha, kDrop);
        const auto name = Upper(item.name);
        Caps(962 + dx, top, kTitle, name, Fade(kName, alpha), false, Align::Left, 0.0F, kDrop);
        float x = 962 + dx + CapsWidth(kTitle, name) + 10;
        for (int i = 0; i < item.stars; ++i, x += 16 * kScale) Icon("legendary.star", x + 6, below(8), 13 * kScale, kName, alpha, kDrop);
        if (item.tagged) Icon("item.tagged", x + 8 * kScale, below(8), 16 * kScale, kName, alpha, kDrop);
        float keyY = below(67);
        const auto rows = fusionhud::hovercard::Rows(item.statsCard, fusionhud::hovercard::FactsOf(item), item.cardRows);
        if (!rows.empty() || item.condition >= 0)
            keyY = StatsCard(950 + dx, below(29), 1270 + dx, rows, item.condition, item.conditionThreshold, kBody, alpha) + 10;
        constexpr float kKey = 16, kAction = 17, kRing = 13;
        const auto ink = Fade(kBody, alpha);
        float hintX = 963 + dx;
        const auto hint = [&](const std::string& key, std::uint32_t pad, const std::string& action, float progress) {
            float actionX = hintX + std::max(23.0F * kScale, KeyCapsWidth(kKey, key, pad) + 6);
            if (progress >= 0) {
                const auto center = fo4::Stage(hintX + kRing, keyY + kKey / 2);
                auto* list = fo4::Canvas();
                list->AddCircle(center, fo4::Px(kRing), Fade(kBlack, alpha * 0.35F), 0, fo4::Px(2.0F));
                if (progress > 0) {
                    constexpr float kTau = 6.2831853F;
                    list->PathArcTo(center, fo4::Px(kRing), -kTau / 4, -kTau / 4 + kTau * std::min(progress, 1.0F), 32);
                    list->PathStroke(ink, 0, fo4::Px(2.0F));
                }
                KeyCaps(hintX + kRing, keyY, kKey, key, pad, ink, Align::Center, kDrop);
                actionX = hintX + 2 * kRing + 8;
            } else {
                KeyCaps(hintX, keyY, kKey, key, pad, ink, Align::Left, kDrop);
            }
            Caps(actionX, keyY, kAction, Upper(action), ink, true, Align::Left, 0.0F, kDrop);
            hintX = actionX + CapsWidth(kAction, Upper(action), true) + 20;
        };
        hint(item.key, item.pad, item.action, -1);
        if (!item.secondAction.empty()) hint(item.secondKey, item.secondPad, item.secondAction, -1);
        for (const auto& extra : item.extra) hint(extra.key, extra.pad, extra.action, extra.progress);
    }

    void CampHintBanner(const CampHint& hint, const Palette& palette, float alpha) {
        Anchor(Edge::Center);
        Caps(960, 600, 16, Upper(hint.text), Fade(Tint(kGold, palette), alpha), true, Align::Center, 0.6F, kDrop);
        if (hint.key.empty()) return;
        const auto action = Upper(hint.action);
        const float width = CapsWidth(13, hint.key) + 10 + CapsWidth(13, action, true);
        const float x = 960 - width / 2;
        Caps(x, 628, 13, hint.key, Fade(Tint(kCream, palette), alpha), false, Align::Left, 0.0F, kDrop);
        Caps(x + CapsWidth(13, hint.key) + 10, 628, 13, action, Fade(Tint(kCream, palette), alpha), true, Align::Left, 0.0F, kDrop);
    }

    void PromptPanelOverlay(const PromptPanel& panel, const Palette& palette, float alpha) {
        Anchor(Edge::Center);
        const auto ink = Fade(Tint(kCream, palette), alpha), title = Fade(Tint(kGold, palette), alpha);
        constexpr float kGap = 26, kKeyGap = 10, kRowWidth = 1300;
        std::vector<std::vector<std::size_t>> rows(1);
        std::vector<float> widths;
        std::vector<std::vector<std::uint32_t>> pads;  // a key naming pad buttons ("Xenon_A") draws their glyphs on a pad
        float row = 0;
        for (std::size_t i = 0; i < panel.prompts.size(); ++i) {
            const auto& prompt = panel.prompts[i];
            pads.push_back(fusionhud::hintbar::NamedPads(prompt.key));
            const float width = KeyCapsWidth(13, prompt.key, pads.back()) + kKeyGap + CapsWidth(13, Upper(prompt.label), true);
            if (!rows.back().empty() && row + kGap + width > kRowWidth) {
                rows.emplace_back();
                row = 0;
            }
            row += (rows.back().empty() ? 0 : kGap) + width;
            rows.back().push_back(i);
            widths.push_back(width);
        }
        const float height = 28 + (panel.subtitle.empty() ? 0 : 24) + (panel.status.empty() ? 0 : 24) + 26 * static_cast<float>(rows.size());
        // Stock compass markers reach up to 917 of the 1080 stage; the panel ends above them.
        float y = 900 - height;
        Caps(960, y, 16, Upper(panel.title), title, true, Align::Center, 0.6F, kDrop);
        y += 28;
        if (!panel.subtitle.empty()) {
            Caps(960, y, 13, Upper(panel.subtitle), ink, false, Align::Center, 0.0F, kDrop);
            y += 24;
        }
        if (!panel.status.empty()) {
            Caps(960, y, 13, Upper(panel.status), Fade(WarningInk(palette), alpha), true, Align::Center, 0.0F, kDrop);
            y += 24;
        }
        for (const auto& indices : rows) {
            float total = 0;
            for (const auto i : indices) total += widths[i];
            total += kGap * static_cast<float>(indices.empty() ? 0 : indices.size() - 1);
            float x = 960 - total / 2;
            for (const auto i : indices) {
                const auto& prompt = panel.prompts[i];
                KeyCaps(x, y, 13, prompt.key, pads[i], ink, kDrop);
                Caps(x + KeyCapsWidth(13, prompt.key, pads[i]) + kKeyGap, y, 13, Upper(prompt.label), ink, true, Align::Left, 0.0F, kDrop);
                x += widths[i] + kGap;
            }
            y += 26;
        }
    }
}
