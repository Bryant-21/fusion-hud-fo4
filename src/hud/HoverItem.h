#pragma once
#include "fusionhud/HudExtras.h"

#include <optional>
#include <string>

namespace RE { class TESBoundObject; class ExtraDataList; }

namespace fusionhud::hoveritem {
    struct Card {
        float damage = -1, armor = -1;
        std::string ammo;
        int ammoCount = -1;
    };
    Card CardOf(RE::TESBoundObject& object, RE::ExtraDataList* extra);

    // Name, key and action stay with the stock rollover.
    // UI thread (HUDMenu's frame); cached per reference.
    std::optional<fusionui::screens::hud::ItemHover> Read();
}
