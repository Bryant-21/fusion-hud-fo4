#pragma once
#include "pipboy/core/QuickBoyRules.h"

#include <cstdint>
#include <string_view>

namespace fusionhud::inspect::cursor {
    // The CursorMenu draws into the renderer of the menu under it (UI::RefreshCursor hands it on). On the screen, and on
    // the flat Quick-Boy screen whose pick follows the screen pointer, FusionUI's arrow lands on the same spot; drawn into
    // the wrist or power armor Pip-Boy it shows on the device, where a screen overlay cannot follow it.
    constexpr bool Replaces(bool standby, bool customRendering, std::string_view renderer) {
        return !standby && (!customRendering || renderer == pipboy::quickboy::kFlatRenderer);
    }

    // Another FusionHUD screen (`others`, its cover bits) or a FusionUI modal already draws its own arrow over the game's.
    constexpr bool DrawsReplacement(bool up, bool fusionModal, std::uint8_t others) {
        return up && !fusionModal && others == 0;
    }
}
