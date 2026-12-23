#pragma once
#include "fusionhud/HudExtras.h"

#include <optional>

// The death tracker ([DeathTracker]): every player death, engine deaths and those a respawn mod reports through
// fusionhud/DeathTracker.h alike, and its knockdowns, per character in a file outside the save.
namespace fusionhud::deathtracker {
// At plugin load, so a reporter finds the table at kGameDataReady.
void Publish();
// kGameDataReady.
void Install();
void BeforeLoad();
// Takes up [DeathTracker] and the character now played. Main thread.
void Sync();
// The rows the element shows; nullopt while both are off. UI thread.
std::optional<fusionui::screens::hud::DeathTracker> Shown();
}
