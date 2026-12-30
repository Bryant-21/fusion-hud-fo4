#pragma once
#include "fusionui/PadText.h"
#include <imgui.h>

#include <string>
#include <string_view>

namespace fusionui::styles::starfield {
    inline constexpr ImU32 kWhite = IM_COL32(255, 255, 255, 255);
    inline constexpr ImU32 kGrey = IM_COL32(0xB7, 0xB7, 0xB7, 255);   // MissionStatus_tf, TipText_tf
    inline constexpr ImU32 kSubtitle = IM_COL32(0xD8, 0xD8, 0xD8, 255);
    inline constexpr ImU32 kSpeaker = IM_COL32(0xEB, 0xEB, 0xBB, 255);
    inline constexpr ImU32 kInkOnLight = IM_COL32(0x2B, 0x2B, 0x2B, 255);
    inline constexpr ImU32 kBacker = IM_COL32(0, 0, 0, 154);          // QuestTextWidget's tiles, 154/256
    inline constexpr ImU32 kRow = IM_COL32(0x3A, 0x43, 0x48, 255);
    inline constexpr ImU32 kGlassRow = IM_COL32(0x26, 0x2A, 0x2E, 200);
    inline constexpr ImU32 kNavy = IM_COL32(0x0C, 0x18, 0x21, 255);
    inline constexpr ImU32 kPanelBand = IM_COL32(0x12, 0x19, 0x23, 245);
    inline constexpr ImU32 kPanelBody = IM_COL32(0x2B, 0x31, 0x3D, 245);
    inline constexpr ImU32 kRule = IM_COL32(0x5E, 0x66, 0x71, 255);
    inline constexpr ImU32 kRed = IM_COL32(230, 28, 36, 255);         // #E61C24
    // Kept under every colour scheme: Starfield's quest markers are never the HUD colour.
    inline constexpr ImU32 kQuest = IM_COL32(0x63, 0xE2, 0xF3, 255);
    inline constexpr ImU32 kLocation = IM_COL32(0x39, 0xAB, 0xC2, 255);  // LocationText_tf

    void SetScheme(bool starfield);
    bool Scheme();

    // Grey literals take the HUD colour at their brightness (white is `hud`); other colours are kept.
    constexpr ImU32 Ink(bool starfieldScheme, ImU32 literal, ImU32 hud) {
        const ImU32 r = literal >> IM_COL32_R_SHIFT & 0xFF, g = literal >> IM_COL32_G_SHIFT & 0xFF, b = literal >> IM_COL32_B_SHIFT & 0xFF;
        if (starfieldScheme || r != g || g != b) return literal;
        const auto scale = [&](unsigned shift) { return ((hud >> shift & 0xFF) * r + 127) / 255 << shift; };
        return scale(IM_COL32_R_SHIFT) | scale(IM_COL32_G_SHIFT) | scale(IM_COL32_B_SHIFT) | (literal & IM_COL32_A_MASK);
    }
    inline ImU32 Ink(ImU32 literal, ImU32 hud) { return Ink(Scheme(), literal, hud); }

    inline std::string Upper(std::string_view text) {
        std::string out(text);
        bool button = false;  // a pad button's token (fusionui/PadText.h) names it in lower case
        for (auto& c : out)
            if (c == padtext::kMark) button = !button;
            else if (!button && c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        return out;
    }
}
