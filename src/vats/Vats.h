#pragma once
// Both stock menus stay open underneath with their 2D layers leased, so the camera, slow motion, targeting, queueing,
// input and the scope's reticle stay the engine's. The reticle stays the stock movie's: scope mods replace its
// overlays, and it is art, not HUD data.
namespace fusionhud::vats {
    // kGameDataReady: chains VATSMenu::AdvanceMovie and registers the screen.
    void InstallVats();
    // kGameDataReady: chains ScopeMenu::AdvanceMovie and registers the read-out.
    void InstallScope();
}
