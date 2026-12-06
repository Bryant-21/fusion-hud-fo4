#pragma once
// The layout editor's own hide lives only in the editor; the layout it saves keeps every piece where and as it was.
#include "core/HudLayout.h"

#include <array>

namespace fusionhud::layouteditor {
    namespace hl = fusionui::core::hudlayout;

    // shortcut: the HUD draw has one hidden alpha (the in-game hide's 25%), so a piece hidden while editing is drawn
    // far off the stage instead; give the layout draw a per-piece skip if the editor ever needs it on screen.
    inline constexpr float kOffStage = 100000.0F;

    inline hl::Layout Shown(hl::Layout layout, const std::array<bool, hl::kCount>& hidden) {
        for (std::size_t i = 0; i < hl::kCount; ++i)
            if (hidden[i]) layout.parts[i].x += kOffStage;
        return layout;
    }

    // Named presets stay: they are the player's saves, not settings.
    inline void ResetLayouts(hl::cfg::Document& document) {
        for (std::size_t family = 0; family < hl::kFamilyCount; ++family) hl::Write(document, static_cast<hl::Family>(family), hl::Layout{});
    }
}
