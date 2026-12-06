#pragma once
#include "core/CurrencyQueue.h"
#include "fusionhud/HudExtras.h"

#include <optional>

namespace fusionhud::currency {
    void Install();
    void BeforeLoad();
    void AfterLoad();
    void SetEnabled(bool enabled);
    // `separate`: its own popup, never folded into a queued one. Any thread.
    void Report(const Award& award, bool separate);
    // UI thread, once per HUD frame; ages and plays sounds only while `gameplay`.
    std::optional<fusionui::screens::hud::CurrencyUpdate> AdvanceHUD(float delta, bool gameplay);
}
