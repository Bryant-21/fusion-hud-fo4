#pragma once
#include "fusionhud/HudExtras.h"

#include <optional>

// [Notifications] sRewardPresentation = "traditional" leaves featured pickups to FO4's popup.
namespace fusionhud::pickups {
    // kGameDataReady.
    void Install();
    void Clear();
    // UI thread, once per HUD frame while no provider's reward shows.
    std::optional<fusionui::screens::hud::Reward> Advance(float delta, bool gameplay);
}
