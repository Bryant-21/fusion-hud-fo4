#pragma once
// Both stock menus stay open underneath with their movies hidden, so every rule stays the engine's. Lockpicking only
// draws the 2D read-out, as an overlay that leaves input with the stock menu. A terminal on the monitor is drawn into a
// texture the movie shows over its own stage, so the movie keeps every input. Full screen hides the movie and sends the
// player's picks back through the movie's own code object (OnMenuItemSelect, SelectHackingWord, HolotapeActivate) and
// the menu's own Accept / Cancel handler. Holotape programs (TerminalHolotapeMenu) and image pages stay the stock
// movie's.
namespace fusionhud::lockterm {
    // kGameDataReady: chains LockpickingMenu::AdvanceMovie and registers the overlay.
    void InstallLockpicking();
    // kGameDataReady: chains TerminalMenu::AdvanceMovie and registers the screen.
    void InstallTerminal();
}
