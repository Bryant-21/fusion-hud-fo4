#pragma once
#include "fusionui/FusionUI.h"

#include <cstdint>

// FO4's arrow keeps the gameplay HUD colour and its own shape under every style (the CursorMenu re-tints it on each
// show), so FusionHUD hides it and draws FusionUI's, in the style's shape and ink. Overlays draw after every game menu,
// so one that covers a menu draws the arrow last itself, over its own rows and cards (Cover + Draw); everywhere else
// the shared overlay Install adds draws it.
namespace fusionhud::inspect::cursor {
    enum Owner : std::uint8_t { kCard = 1, kList = 2, kMultiActivate = 4, kDialogue = 8, kTerminal = 16, kSpecial = 32, kMenus = 64 };
    // Game thread, every frame the owner's overlay is up (the CursorMenu re-shows its arrow, and a cover not renewed lapses
    // within a few frames), and once when it goes.
    void Cover(Owner owner, bool covering);
    // Render thread, last in the owner's Draw. `ink`: an IM_COL32, or 0 for the menu color.
    void Draw(const fusionui::FrameContext& frame, std::uint32_t ink = 0);
    // After every other FusionHUD client registers, so the shared overlay draws above theirs.
    void Install();
}
