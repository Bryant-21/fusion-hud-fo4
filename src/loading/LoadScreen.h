#pragma once
// The engine's own 3D load-screen model, camera and controls stay; only LoadingMenu's 2D movie hides, from its load,
// and shows again if the overlay never draws. A converted New Vegas script's SetLoadScreenTexture for the screen FO4
// picked replaces the model.
namespace fusionhud::loading {
    // kGameDataReady: chains LoadingMenu's AdvanceMovie and registers the overlay.
    void Install();
    bool Enabled();
    // BSScaleformManager::LoadMovie loaded LoadingMenu's movie: hides it. The providers' backdrop is asked for at the first
    // advance, once the game has picked its screen for the destination.
    void MovieLoaded(RE::IMenu& menu);
    // LoadingMenu is open and hides the screen under it (its black or its tip, stock or native). Any thread.
    bool Covering();
}
