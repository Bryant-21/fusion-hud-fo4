#pragma once
#include "fusionframework/Config.h"
#include "hud/ConfigRules.h"

#include <filesystem>
#include <functional>
#include <memory>

namespace fusionhud::settings {
    std::filesystem::path Path();
    // Written from the shipped defaults when missing; the parsed copy is reused for up to a second.
    fusionframework::config::Document Load();
    // Load() shared by readers that do not edit it; rebuilt at most once a second or after Update().
    std::shared_ptr<const fusionframework::config::Document> Loaded();
    // Load() as the plugin acts on it (config::OverridesFor); never written back, the settings page edits Load().
    // [Workbench] bUseOriginalMenus also reads every workbench toggle off. Rebuilt at most once a second or after Update().
    std::shared_ptr<const fusionframework::config::Document> Effective();
    config::Elements Elements();
    // sElements = "hints": install-time hooks that cannot pass through (the Quick-Boy view) are skipped.
    bool HintsOnly();
    // sElements is "hints" or "off": the HUD's per-frame hooks pass through to the game. Live, so On can come back without a restart.
    bool Standby();
    // sElements is anything but "on": the same for the menus' and the Pip-Boy's hooks.
    bool MenuStandby();
    bool Update(const std::function<void(fusionframework::config::Document&)>& edit);
    bool Reset();
}
