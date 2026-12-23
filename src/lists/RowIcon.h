#pragma once
#include "hud/ItemIcons.h"
#include "hud/Pull.h"
#include "lists/ItemSorter.h"

namespace fusionhud::lists {
    // A provider's own art comes before the category's tag icon. Empty: the item's catalog or render key (itemicons::Key).
    inline std::string PreferredRowIcon(const RE::TESBoundObject& object, const itemsorter::Row& sorted, const pull::ItemRow& provided) {
        if (!provided.icon.empty()) {
            if (auto key = itemicons::ListArtKey(provided.icon); !key.empty()) return key;
        }
        if (!provided.art.empty()) return provided.art;
        return itemsorter::IconKey(&object, sorted);
    }
}
