#pragma once
#include "pipboy/core/QuickBoyRules.h"

#include <array>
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

    // An owner whose screen stopped without uncovering lapses after `grace` cursor frames, so the game's arrow is never
    // left hidden with none drawn.
    constexpr std::uint8_t LiveCovers(std::uint8_t owners, const std::array<std::uint32_t, 8>& seen, std::uint32_t frame,
                                      std::uint32_t grace) {
        std::uint8_t live{};
        for (std::size_t bit = 0; bit < seen.size(); ++bit)
            if ((owners >> bit & 1u) && frame - seen[bit] <= grace) live |= static_cast<std::uint8_t>(1u << bit);
        return live;
    }
}
