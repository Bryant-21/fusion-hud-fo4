#pragma once
// [Status] bPowerArmorNormalHud: FO4's helmet HUD (PowerArmorGeometry's dash and the plane PowerArmorHUDMenu draws on) is
// culled after the engine's own UpdatePowerArmorHUD, the state that function leaves them in for third person, while the
// native HUD draws its normal frame with a fusion core gauge. PowerArmorHUDMenu stays open: its compass still feeds the HUD.
namespace fusionhud::powerarmorhud {
    // kGameDataReady.
    void Install();
    // Any thread; read on the next helmet update.
    void SetHidden(bool hidden);
}
