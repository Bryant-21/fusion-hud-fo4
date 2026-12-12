#pragma once
// [Status] bPowerArmorNormalHud: FO4's helmet HUD is switched off after the engine's own UpdatePowerArmorHUD.
// PowerArmorHUDMenu stays open: its compass still feeds the HUD.
#include "fusionhud/HelmetDial.h"

namespace fusionhud::powerarmorhud {
    // kGameDataReady.
    void Install();
    // Any thread; read on the next helmet update.
    void SetHidden(bool hidden);
    // Main thread: where the helmet's compass is on screen, nullopt while FO4 does not draw it.
    std::optional<helmetdial::Dial> CompassDial();
}
