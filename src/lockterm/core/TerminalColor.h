#pragma once
#include "fusionframework/Config.h"

#include <algorithm>
#include <cstdint>
#include <optional>

namespace fusionhud::lockterm {
    // [Terminals] iColorMode 1: the player's own terminal color, 0xRRGGBB. Nothing: a terminal keeps the color of where it
    // draws, the Pip-Boy's on a terminal's or the Pip-Boy's screen and the HUD's full screen.
    inline std::optional<std::uint32_t> OwnColor(const fusionframework::config::Document& ini) {
        if (!ini.GetBool("Terminals", "bEnabled", true) || ini.GetInt("Terminals", "iColorMode", 0) != 1) return std::nullopt;
        const auto channel = [&](const char* key, std::int64_t fallback) {
            return static_cast<std::uint32_t>(std::clamp(ini.GetInt("Terminals", key, fallback), std::int64_t{0}, std::int64_t{255}));
        };
        return channel("iColorR", 18) << 16 | channel("iColorG", 255) << 8 | channel("iColorB", 21);
    }
}
