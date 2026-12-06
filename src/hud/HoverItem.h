#pragma once
#include "fusionhud/HudExtras.h"

#include <optional>

namespace fusionhud::hoveritem {
    // Name, key and action stay with the stock rollover.
    // UI thread (HUDMenu's frame); cached per reference.
    std::optional<fusionui::screens::hud::ItemHover> Read();
}
