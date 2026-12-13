#pragma once
#include "core/HintKeys.h"

namespace fusionhud::hintkeys {
    // The keyboard keys the open menus read through the control map.
    std::vector<std::uint32_t> MenuKeys();
    bool Typing();
    // UI thread. Once per hint and key, for the player to pass on to the mod's author.
    void LogClash(const std::string& mod, const std::string& id, std::string_view key, std::string_view winner);
}
