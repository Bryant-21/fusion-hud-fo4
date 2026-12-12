#pragma once
#include "core/HudLayout.h"
#include "fusionui/modern/Theme.h"
#include "fusionhud/HudExtras.h"
#include <algorithm>
#include <array>
#include <optional>
#include <span>
#include <vector>

namespace fusionui::core::hud::styles {
    inline std::string QuestNoticeText(const fusionui::screens::hud::Reward& reward) {
        auto header = std::string_view(reward.header);
        while (!header.empty() && (header.back() == ':' || header.back() == ' ')) header.remove_suffix(1);
        return header.empty() ? reward.title : reward.title.empty() ? std::string(header) : std::string(header) + ": " + reward.title;
    }
    inline std::optional<float> NoticeLife(const fusionui::screens::hud::Reward& reward, modern::theme::Family family) {
        using modern::theme::Family;
        using fusionui::screens::hud::RewardKind;
        if (family == Family::Skyrim) {
            if (reward.kind == RewardKind::Discovered) return 169.0F / 24;
            if (reward.kind == RewardKind::QuestStarted || reward.kind == RewardKind::QuestCompleted || reward.kind == RewardKind::EventCompleted) {
                const auto text = QuestNoticeText(reward);
                const auto glyphs = std::count_if(text.begin(), text.end(), [](unsigned char c) { return (c & 0xC0) != 0x80; });
                return (static_cast<float>(glyphs) + 62) / 24;
            }
        }
        if (family == Family::Starfield && reward.kind == RewardKind::Discovered) return 138.0F / 30;
        return {};
    }
    struct LevelUpMovieSlot {
        int frame{-1};
        std::array<float, 4> box{};
    };
    struct Lane { float x, y, width; };
    struct OverlayLayout { Lane currency, challenge, reputation, reward, radio, casino; float nameplateWidth; };

    enum class NoticeGroup { Notices, Quest, Center };
    struct NoticeReservations {
        int frame{-1};
        std::array<float, 3> bottoms{};
        std::optional<std::array<float, 3>> card;  // this frame's left quest Vault Boy card: top, right, bottom
        void Reserve(int currentFrame, float bottom, NoticeGroup group) {
            Fresh(currentFrame);
            auto& occupied = bottoms[static_cast<std::size_t>(group)];
            occupied = std::max(occupied, bottom);
        }
        float Top(int currentFrame, float preferred, NoticeGroup group) const {
            return frame == currentFrame ? std::max(preferred, bottoms[static_cast<std::size_t>(group)] + 12) : preferred;
        }
        void Card(int currentFrame, float top, float right, float bottom) {
            Fresh(currentFrame);
            card = std::array{top, right, bottom};
        }
        std::optional<std::array<float, 3>> CardNow(int currentFrame) const { return frame == currentFrame ? card : std::nullopt; }

    private:
        void Fresh(int currentFrame) {
            if (frame != currentFrame) { bottoms = {}; card.reset(); frame = currentFrame; }
        }
    };

    // In the fo76 style the quest banners (1920 stage) sit under the enemy meter's whole block: the stealth brackets
    // (to 145) and the health and resistance row (to 182) we add under the meter would run into the banner header at 153.
    inline constexpr float kFo76EnemyBlockBottom = 182, kFo76QuestBannerDrop = 52;
    // The drop applies only while that block shows (fo76 Hud.cpp reserves it in the centre group). `centerTop` is
    // NoticeTop(0, NoticeGroup::Center) this frame.
    inline float Fo76QuestBannerDrop(float centerTop) { return centerTop > kFo76EnemyBlockBottom ? kFo76QuestBannerDrop : 0.0F; }
    // The fo76 style's centred quest Vault Boy sits directly under the banner (to 230 before the drop) and takes the same
    // drop, clear of the activate brackets at 540 - 19. Its level-up art, LEVEL UP and hint stack fit between that card
    // (to 490 with the drop) and the currency flyout (from 697).
    inline constexpr float kFo76QuestBannerBottom = 230, kFo76VaultBoyTop = kFo76QuestBannerBottom + 8, kFo76VaultBoyHeight = 200;
    // The fo76minimal style shrinks the notices about the crosshair's row (StyleFit, pivot 540), which pulls the quest
    // banner and its Vault Boy card down onto the crosshair. Both are drawn this much higher there.
    inline float Fo76BannerLift(hudlayout::Family family) {
        const auto fit = hudlayout::StyleFit(family, hudlayout::Id::Notifications);
        return fit.pivotY * (1 - fit.scale) / fit.scale;
    }
    inline constexpr float kFo76LevelUpArtY = 560, kFo76LevelUpArtSize = 130, kFo76LevelUpTextY = 628, kFo76LevelUpHintY = 678;
    // FNV's XP ruler, raised so its gain and LEVEL UP text clear the HEAT and FERAL rows (539-572) under it.
    inline constexpr float kClassicXpRulerY = 482;
    // FNV's compass, measured on an in-game capture in cardinal cap heights (30 px there, 11 here): enemies are bars
    // 0.3 x 0.67 caps that stand on the cardinals' cap line and rise toward the bracket rule, stopping 0.4 caps under
    // it. The strip dropped 5 from 648 to make that room under the rule (659-661); location pins stay under the strip.
    inline constexpr float kClassicCompassBracketY = 659, kClassicCompassStripY = 653, kClassicCompassCapLine = kClassicCompassStripY + 19;
    inline constexpr float kClassicCompassEnemyWidth = 3, kClassicCompassEnemyTop = kClassicCompassCapLine - 7;
    // One straight-ahead x for the bracket's notch, the strip's heading and every marker: the notch sits 454/1403 into
    // the bracket art (drawn at x 42, 400 wide), not mid-strip. The strip's 291-wide window (from x 45) stays put.
    inline constexpr float kClassicCompassBracketX = 42, kClassicCompassBracketWidth = 400;
    inline constexpr float kClassicCompassCentreX = kClassicCompassBracketX + kClassicCompassBracketWidth * 454 / 1403;
    inline constexpr float kClassicCompassStripX = 45, kClassicCompassStripWidth = 291, kClassicCompassStripPeriod = 291 * 1024.0F / 365;
    // The bracket's inside runs from its left hook (art column 47) to its rule's end (955), off-centre about the notch.
    inline constexpr float kClassicCompassMarkerLeft = kClassicCompassBracketX + kClassicCompassBracketWidth * 47 / 1403 + 4.5F;
    inline constexpr float kClassicCompassMarkerRight = kClassicCompassBracketX + kClassicCompassBracketWidth * 955 / 1403 - 4.5F;
    // An out-of-view quest marker parks where its band end reads, as in the other styles: pinned to the bracket's
    // ends it jumped right, since the bracket reaches further right of the notch than the view does.
    inline float ClassicCompassMarkerX(float position, float halfViewDegrees) {
        position = std::clamp(position, -1.0F, 1.0F);
        return std::clamp(kClassicCompassCentreX + position * halfViewDegrees / 360 * kClassicCompassStripPeriod, kClassicCompassMarkerLeft,
                          kClassicCompassMarkerRight);
    }

    // Where each notice group starts. FO4's hudmenu.swf has fixed slots: HUDNotificationsGroup_mc's messages at its
    // (64, 36), the quest Vault Boy card (QuestVaultBoy_mc; its art is at 77 in game), QuestUpdates_mc at (61, 244) and
    // XPMeter_mc / ObjectiveUpdates_mc at (62 / 64, 308). The other games print their quest notice in their message
    // lane (Skyrim centres it with its other centre notices).
    struct NoticeAnchors {
        float messages, vaultBoy, quest, objectives;
        NoticeGroup questGroup;
    };
    inline NoticeAnchors Notices(modern::theme::Family family) {
        using modern::theme::Family;
        switch (family) {
        case Family::Fallout4: return {36, 77, 246, 308, NoticeGroup::Quest};
        case Family::Skyrim: return {230, 40, 152.5698F, 230, NoticeGroup::Center};
        case Family::Starfield: return {40, 40, 75.05F / 1.5F, 40, NoticeGroup::Notices};
        default: return {40, 40, 80, 40, NoticeGroup::Notices};
        }
    }

    inline OverlayLayout Overlays(modern::theme::Family family) {
        using modern::theme::Family;
        switch (family) {
        case Family::Fallout4:
            return {{64, 36, 400}, {64, 82, 400}, {884, 210, 350}, {61, 310, 460}, {900, 362, 340}, {465, 435, 350}, 200};
        case Family::Fallout3:
        case Family::NewVegas:
            return {{964, 36, 270}, {884, 90, 350}, {884, 192, 350}, {420, 280, 430}, {884, 362, 350}, {465, 435, 350}, 252};
        case Family::Skyrim:
            return {{72.4F, 56.95F, 300}, {884, 100, 350}, {884, 210, 350}, {420, 290, 430}, {884, 362, 350}, {884, 486, 350}, 215};
        default:
            return {{964, 36, 270}, {884, 90, 350}, {884, 192, 350}, {68, 290, 460}, {884, 362, 350}, {465, 435, 350}, 167.3F / 1.5F};
        }
    }

    struct DetailRow {
        struct Resistance { float iconCentre, valueX; };
        std::vector<Resistance> resistances;
        float right;
    };
    inline DetailRow PackDetailRow(float left, float healthWidth, std::span<const float> valueWidths, float icon, float gap) {
        DetailRow row{{}, left + healthWidth};
        for (const float width : valueWidths) {
            const float iconLeft = row.right + gap;
            row.resistances.push_back({iconLeft + icon / 2, iconLeft + icon + 2});
            row.right = iconLeft + icon + 2 + width;
        }
        return row;
    }

    // These Tales additions keep the existing producer lifetimes; their fades are not native game tracks.
    inline float OverlayAlpha(float age, float life, modern::theme::Family family) {
        if (age < 0 || age >= life) return 0;
        const float fade = family == modern::theme::Family::Skyrim ? 0.3F : 0.2F;
        return std::min(std::clamp(age / fade, 0.0F, 1.0F), std::clamp((life - age) / fade, 0.0F, 1.0F));
    }
}
