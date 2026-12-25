#pragma once
#include "fusionhud/Hud.h"

namespace fusionhud::mwb {
    inline void ApplyCounts(fusionui::screens::hud::Right& right, int capacity, int clip, int reserve) {
        if (!right.ammo || right.chambered) return;
        auto& [loaded, spare] = *right.ammo;
        if (loaded == 999 && clip > 999) loaded = clip;
        // Fusion HUD already accounts for both magazines when the hands share ammunition.
        if (!right.leftAmmo && spare == 999 && reserve > 999) spare = reserve;
        if (capacity > 0 && loaded > capacity) {
            --loaded;
            right.chambered = true;
        }
    }
}
