#pragma once

#include "fusionhud/Hud.h"

#include <optional>

namespace RE { class TESObjectREFR; }

namespace fusionhud::aiduse {
    void Install();
    // UI thread.
    std::optional<fusionui::screens::hud::RolloverHint> Hint(const RE::TESObjectREFR* reference);
}
