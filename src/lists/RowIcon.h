#pragma once
#include "hud/ItemIcons.h"
#include "hud/Pull.h"
#include "lists/ItemSorter.h"

namespace fusionhud::lists {
    inline std::string PreferredRowIcon(const RE::TESBoundObject& object, const itemsorter::Row& sorted, const pull::ItemRow& provided) {
        if (!provided.icon.empty()) {
            if (auto key = itemicons::ListArtKey(provided.icon); !key.empty()) return key;
        }
        if (auto tag = itemsorter::IconKey(&object, sorted); !tag.empty()) return tag;
        if (const auto fixed = itemicons::FixedListArt(object); !fixed.empty()) {
            if (auto key = itemicons::ListArtKey(fixed); !key.empty()) return key;
        }
        return provided.art;
    }
}
