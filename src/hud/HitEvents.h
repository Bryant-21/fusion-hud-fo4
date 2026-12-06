#pragma once
#include "core/HudAnim.h"

#include <array>

namespace fusionhud::hits {
void Install();
fusionui::core::hud::HitAges Ages(bool kills);  // any thread
// Top, right, bottom, left. Any thread.
std::array<float, 4> EdgeFlash();
}
