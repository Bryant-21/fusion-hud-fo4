#pragma once
#include "core/HudAnim.h"
#include "fusionframework/Config.h"

#include <array>
#include <string>

namespace fusionhud::settings {
    // 1.2.0 picked a crosshair per state; [Crosshair] sStyle took the place of those keys. Their game becomes sStyle
    // (unless the file already sets it) and the keys go. False when the file had none of them.
    inline bool MigrateCrosshairStates(fusionframework::config::Document& doc) {
        constexpr std::array keys{"sGun", "sDot", "sActivate", "sCommand"};
        std::array<std::string, keys.size()> values;
        bool found = false;
        for (std::size_t i = 0; i < keys.size(); ++i) {
            values[i] = doc.GetString("Crosshair", keys[i], "");
            found = doc.Remove("Crosshair", keys[i]) || found;
        }
        if (found && !doc.Has("Crosshair", "sStyle"))
            doc.Set("Crosshair", "sStyle", std::string(fusionui::core::hud::CrosshairSetFromStateKeys(values)));
        return found;
    }
}
