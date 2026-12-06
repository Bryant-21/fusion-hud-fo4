#pragma once
// Rules of FO4's vatsmenu.swf and scopemenu.swf the native screens follow; engine-free so the tests check them.
#include "fusionui/Abi.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace fusionhud::vats {
    // The pad button each stock hint names beside its PC key (VATSMenu.as / ScopeMenu.as BSButtonHintData).
    inline std::uint32_t PadFor(std::string_view key) {
        if (key == "Q") return FUSIONUI_PAD_RT;     // Select (queue a shot)
        if (key == "E") return FUSIONUI_PAD_A;      // Accept
        if (key == "Tab") return FUSIONUI_PAD_B;    // Return / Abort
        if (key == "W,S") return FUSIONUI_PAD_LS;   // Body part
        if (key == "A,D") return FUSIONUI_PAD_RS;   // Cycle targets
        if (key == "Space") return FUSIONUI_PAD_X;  // Execute critical
        if (key == "Alt") return FUSIONUI_PAD_LS;   // Hold breath (L3)
        return FUSIONUI_PAD_A;
    }

    // PartInfo.SetActionCount: TargetBracketsInstance stops on frame min(count, 4) and hides at 0.
    inline int Queued(bool bracketsShown, double frame) {
        if (!bracketsShown || !std::isfinite(frame)) return 0;
        return std::clamp(static_cast<int>(frame), 1, 4);
    }

    // SetChanceToHit writes the bare number; -1 while the field is still empty.
    inline int Chance(std::string_view text) {
        int value = -1;
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        return error == std::errc{} && end == text.data() + text.size() ? std::clamp(value, 0, 100) : -1;
    }

    // PartInfoTinted's "flashing" loop on the selected part: its alpha falls from 1 to 0.2 over frames 1..15 and comes
    // back by frame 30, then jumps to frame 2 (24 fps).
    inline float Fo4Pulse(float age) {
        constexpr float kFps = 24, kLoop = 29;
        const float frame = std::fmod(std::max(age, 0.0F) * kFps, kLoop);
        const float t = frame <= 14 ? frame / 14 : (kLoop - frame) / 15;
        return 1.0F - 0.8F * std::clamp(t, 0.0F, 1.0F);
    }

    // PartInfo.UpdateElementVisibility, in the part's own units (y down from the part's point): the info bracket wraps
    // the chance and, above it, the health bar and the name while they show; never narrower than 60.
    struct PartBox {
        float top, bottom, width;
    };
    inline constexpr float kChanceTop = -12.3F, kChanceBottom = 16.1F, kHealthTop = -24.3F, kNameTop = -45.9F;
    inline PartBox Fo4PartBox(bool nameShown, bool healthShown, float contentWidth) {
        const float top = nameShown ? kNameTop : healthShown ? kHealthTop - 6 : kChanceTop;
        return {top, kChanceBottom, std::max(contentWidth + 6, 60.0F)};
    }

    // A zoom's FOV multiplier (BGSZoomData) as the magnification it gives; 0 when it does not zoom in.
    inline float Magnification(float fovMult) {
        return std::isfinite(fovMult) && fovMult > 0.0F && fovMult < 1.0F ? 1.0F / fovMult : 0.0F;
    }
}
