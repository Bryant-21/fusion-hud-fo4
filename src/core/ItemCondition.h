#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

namespace fusionhud::itemcondition {
    // A provider's answer wins. Without one, gear shows its own ExtraHealth only where we replace the stock HUD clips
    // (world hover, quick loot, the weapon meter): condition mods with no provider draw there, but add their own row to
    // item cards. Other forms are left out: food's ExtraHealth can mark spoilage.
    inline std::optional<float> Of(bool claimed, std::optional<float> provided, std::optional<float> native, bool gear, bool hudSurface) {
        if (claimed) return provided;
        if (!gear || !hudSurface || !native || !std::isfinite(*native)) return std::nullopt;
        return std::clamp(*native, 0.0F, 2.0F);
    }

    // As ExtraDataList::GetHealth reads it: an undamaged power armor piece carries no ExtraHealth.
    inline std::optional<float> Native(std::optional<float> extraHealth, bool powerArmor, std::uint32_t formHealth) {
        if (extraHealth) return extraHealth;
        if (powerArmor && formHealth > 0) return 1.0F;
        return std::nullopt;
    }
}
