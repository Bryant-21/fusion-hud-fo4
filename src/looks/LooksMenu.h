#pragma once
// Edits go through the stock LooksMenu's BGSCodeObj (movie hidden at alpha 0, confirmClose), so the engine's queueing,
// undo and face regeneration stay its own.
namespace fusionhud::looks {
    // kGameDataReady: chains LooksMenu::AdvanceMovie and registers the menu.
    void Install();
}
