#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>
#include "fusionui/modern/Theme.h"
#include "core/StyleFonts.h"
#include "fusionui/Common.h"

#include <imgui.h>

namespace fusionui::core::hud::styles {
    // Quest trackers: the title in the full HUD colour, its objectives dimmer. A chosen value, not a measured one.
    inline constexpr float kObjectiveAlpha = 0.65F;
    struct TrackerInk { ImU32 title, objective; };
    // Pure in the HUD colour and the frame's alpha: no combat dim or cached state, so a style switch at runtime draws
    // the tracker exactly as startup does.
    inline TrackerInk QuestTrackerInk(ImU32 hud, float alpha) {
        const auto faded = [&](float a) {
            const auto value = static_cast<float>(hud >> IM_COL32_A_SHIFT & 0xFFu) * std::clamp(a, 0.0F, 1.0F);
            return (hud & ~IM_COL32_A_MASK) | static_cast<ImU32>(value + 0.5F) << IM_COL32_A_SHIFT;
        };
        return {faded(alpha), faded(alpha * kObjectiveAlpha)};
    }
    inline ImU32 Brighter(ImU32 color) {
        const auto lift = [&](int shift) { return ((((color >> shift) & 0xFFu) + 255u + 1u) / 2u) << shift; };
        return lift(IM_COL32_R_SHIFT) | lift(IM_COL32_G_SHIFT) | lift(IM_COL32_B_SHIFT) | (color & IM_COL32_A_MASK);
    }
    inline ImU32 DamageNumberInk(ImU32 base, bool crit, bool resisted) {
        if (crit) return Brighter(base);
        if (!resisted) return base;
        const auto alpha = static_cast<ImU32>(static_cast<float>(base >> IM_COL32_A_SHIFT & 0xFFu) * 0.7F + 0.5F);
        return (base & ~IM_COL32_A_MASK) | alpha << IM_COL32_A_SHIFT;
    }
    // A key label without the ")" FO4's own hint glyphs end with ("E)"), so each style frames it once: "E) Take", "[E] Take".
    inline std::string_view HintKey(std::string_view key) {
        if (key.size() > 1 && key.ends_with(')')) key.remove_suffix(1);
        return key;
    }
    inline bool PadShown(std::uint32_t pad) {
        return fusionui::common::IsPadGlyph(pad) && fusionui::common::ActiveDevice() == FUSIONUI_DEVICE_GAMEPAD;
    }
    struct FillSpan { float start, width; };
    inline FillSpan CenteredHealthFill(float left, float width, float health, float rads) {
        const float available = 1 - std::clamp(rads, 0.0F, 1.0F);
        const float filled = width * std::clamp(health, 0.0F, available);
        return {left + (width * available - filled) / 2, filled};
    }

    using core::styles::FontEm;

    inline constexpr float kNeedLow = 0.3F;
    struct NeedIconLook { bool shown; float fill; bool low; };
    inline NeedIconLook NeedIcon(float value) {
        if (value < 0) return {false, 0, false};
        return {true, std::min(value, 1.0F), value < kNeedLow};
    }

    inline float AreaCaptionAlpha(bool inside, float age) {
        if (age < 0) return inside ? 1.0F : 0.0F;
        const float fade = std::clamp(age / 0.25F, 0.0F, 1.0F);
        return inside ? fade : 1 - fade;
    }

    inline constexpr std::array<int, 40> SkyrimFade{
        0, 5, 13, 18, 26, 31, 38, 44, 51, 59, 64, 72, 77, 84, 90, 97, 105, 110, 118, 123,
        131, 136, 143, 148, 156, 164, 169, 177, 182, 189, 195, 202, 210, 215, 223, 228, 236, 241, 248, 256};
    inline constexpr std::array<int, 15> SkyrimStaminaFlash{1, 38, 74, 110, 147, 183, 219, 255, 255, 255, 255, 192, 128, 64, 0};

    // MagickaBar marks the frames it draws in; the pieces that share its default spot (Skyrim's condition meter,
    // FO4's rads gain, Starfield's heat meter) step aside in them.
    struct MagickaMark { int frame = -1; };
    inline void MarkMagicka() { fusionui::common::ContextSlot<MagickaMark>().frame = ImGui::GetFrameCount(); }
    inline bool MagickaDrawn() { return fusionui::common::ContextSlot<MagickaMark>().frame == ImGui::GetFrameCount(); }

    struct MeterPose { float fill, alpha, flash; };

    class SkyrimMeter {
    public:
        void Wake() { direction_ = 1; }
        MeterPose Advance(float value, float penalty, float delta, bool flashing = false) {
            value = std::clamp(value, 0.0F, 1.0F);
            if (value != previous_ || penalty < penalty_ || penalty > 0) direction_ = 1;
            previous_ = value;
            penalty_ = penalty;
            remainder_ += std::max(0.0F, delta) * 24;
            int steps = static_cast<int>(std::floor(remainder_));
            remainder_ -= static_cast<float>(steps);
            fill_ += std::clamp(value - fill_, -0.03F * steps, 0.02F * steps);
            if (direction_ > 0) {
                const int forward = std::min(steps, 200 - frame_);
                frame_ += forward;
                steps -= forward;
                if (frame_ == 200) { frame_ = 199; direction_ = -1; }
            }
            if (direction_ < 0) {
                frame_ = std::max(1, frame_ - steps);
                if (frame_ == 1) direction_ = 0;
            }
            if (flashing) flashAge_ = flashAge_ < 0 ? 0 : flashAge_ + std::max(0.0F, delta);
            else flashAge_ = -1;
            const auto flashFrame = flashing ? static_cast<std::size_t>(flashAge_ * 24) % SkyrimStaminaFlash.size() : 0;
            return {fill_, SkyrimFade[static_cast<std::size_t>(std::min(frame_, 40) - 1)] / 256.0F,
                    flashing ? SkyrimStaminaFlash[flashFrame] / 255.0F : 0};
        }
        int Frame() const { return frame_; }
    private:
        float previous_{1}, penalty_{}, fill_{1}, remainder_{}, flashAge_{-1};
        int frame_{1}, direction_{};
    };

}
