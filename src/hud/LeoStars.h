#pragma once

// Legendary Effect Overhaul (Dank_LEO.esp) puts an item's 2nd-5th legendary effects on its own attach points,
// which the game never counts. Without B21_Legendary, whose reader answers first, this counts them.
namespace fusionhud::leostars {
    // kGameDataReady. Does nothing when LEO is not loaded.
    void Install();
}
