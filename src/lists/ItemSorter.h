#pragma once
#include "core/ItemSorterRules.h"

#include <string_view>

namespace RE { class TESBoundObject; }

namespace fusionhud::itemsorter {
    void Load();
    Options Settings();
    // `shown` is the name the game shows (an instance name can carry the tag its naming plugin gave). Any thread.
    Row Of(const RE::TESBoundObject* object, std::string_view shown);
    int GlyphOf(const RE::TESBoundObject* object, const Row& row);
    std::string IconKey(const Row& row);
}
