#pragma once
// The icons are cut once at load, off the main thread.
#include "core/FusionIconRules.h"
#include "core/ItemSorterRules.h"
#include "hud/ItemIcons.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace RE { class TESBoundObject; }

namespace fusionhud::fusionicons {
    // kGameDataReady, after itemsorter::Load.
    void Load();
    // `flat` is drawn instead when the library's icon turns out unreadable.
    std::string Key(const RE::TESBoundObject* object, const itemsorter::Row& row, std::string_view flat);
    itemicons::Lookup Find(std::string_view key, int grid);
    std::uint64_t Revision();
}
