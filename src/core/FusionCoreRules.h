#pragma once
#include <algorithm>
#include <cmath>
#include <format>
#include <string>
#include <string_view>

// [Status] bPowerArmorNormalHud's fusion core gauge, from what UpdatePowerArmorHUD feeds the helmet's core dial.
namespace fusionhud::fusioncore {
    inline constexpr std::string_view kIcon = "hud.fusioncore";
    // POWER_ARMOR_BATTERY over fNewBatteryCapacity: the inserted core's charge, 0..1.
    inline float Charge(float battery, float capacity) {
        return capacity > 0 && std::isfinite(battery) ? std::clamp(battery / capacity, 0.0F, 1.0F) : 0.0F;
    }
    // Rounded up, so a core with any charge left never reads 0%.
    inline std::string Percent(float charge) { return std::format("{}%", static_cast<int>(std::ceil(std::clamp(charge, 0.0F, 1.0F) * 100 - 1e-3F))); }
    inline std::string Count(int cores) { return std::format("x{}", std::max(cores, 0)); }
    inline bool Empty(float charge) { return !(charge > 0); }
}
