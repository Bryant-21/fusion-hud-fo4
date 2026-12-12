#pragma once
#include "core/ItemSorterRules.h"

#include <optional>
#include <string>
#include <string_view>

namespace RE { class TESBoundObject; }

namespace fusionhud::itemsorter {
    // Through the engine's file system, so files read loose or from a BA2. Main thread.
    std::optional<std::string> ReadDataFile(const std::string& path);
    // kGameDataReady.
    void Load();
    // Load has read the tag configurations, so Installed() stops changing. Any thread.
    bool TagsRead();
    Options Settings();
    // `shown` is the name the game shows (an instance name can carry the tag its naming plugin gave). Any thread.
    Row Of(const RE::TESBoundObject* object, std::string_view shown);
    int GlyphOf(const RE::TESBoundObject* object, const Row& row);
    std::string IconKey(const RE::TESBoundObject* object, const Row& row);
}
