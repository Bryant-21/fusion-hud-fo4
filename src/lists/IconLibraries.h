#pragma once
// Converted once from the player's installed FallUI libraries and cached in FusionHUD/icons/libraries.
#include "hud/ItemIcons.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace fusionhud::iconlibraries {
    // kGameDataReady, after itemsorter::Load: converts the libraries whose cache is missing or stale, off the main thread.
    void Load();
    std::vector<std::string> Names();
    std::string Key(std::string_view tag);
    itemicons::Lookup Find(std::string_view key, int grid);
    std::uint64_t Revision();
}
