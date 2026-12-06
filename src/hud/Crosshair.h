#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>

namespace fusionhud::statushud {
// bNoBloom is visual only; the game keeps its own spread.
inline std::atomic_bool crosshairNoBloom{};
inline float CrosshairRadius(float left, float right, float screenWidth, float spread,
                             float minimum, float maximum, bool noBloom = false)
{
    if (!std::isfinite(screenWidth) || screenWidth <= 0 || !std::isfinite(spread) ||
        !std::isfinite(left) || !std::isfinite(right) || !std::isfinite(minimum) ||
        !std::isfinite(maximum) || maximum < minimum) return -1;
    if (noBloom) return minimum;
    return std::clamp(left + (right - 2 * left) * spread / screenWidth, minimum, maximum);
}
void InstallCrosshairPresentation();
}
