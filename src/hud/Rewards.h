#pragma once
#include "core/RewardRules.h"

#include <optional>

namespace fusionhud::rewards {
    // Any thread.
    Presentation Current();
    // UI thread, once per HUD frame.
    std::optional<hud::Reward> Advance(std::optional<hud::Reward> facts, bool gameplay);
}
