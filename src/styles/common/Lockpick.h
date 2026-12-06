#pragma once
#include "lockterm/core/LockTerm.h"
#include "hud/UiText.h"

#include <string>

namespace fusionhud::lockpick {
    // What LockpickingMenu's 2D layer shows; the lock, the pick and the screwdriver stay the engine's 3D scene.
    struct View {
        std::string levelText;  // LockLevelText as the game wrote it ("NOVICE LOCK")
        std::string picksText;  // NumLockpicksText ("21 Bobby Pins Left")
        std::string level;
        lockterm::Picks picks;
        std::string exitKey = "Tab";
        std::string exitLabel = fusionhud::i18n::Text("$FusionHUD_Exit", "Exit");
    };

    void Draw(const View& view);
}
