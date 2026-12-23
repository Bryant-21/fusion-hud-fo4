#pragma once
// [MessageBoxes] bQuickConfirm (messagebox/core/QuickConfirmRules.h). The stock box still opens, hidden, and is answered
// through its own BGSCodeObj press, so the game's callback does what its "yes" does.
#include "messagebox/core/QuickConfirmRules.h"

namespace RE { class IMenu; }

namespace fusionhud::messagebox::quick {
    Options Read();
    // Main thread, while the box shows the message it asks about.
    bool SkipsMessage(RE::IMenu& messageBoxMenu);
    bool SkipsExamineConfirm();
}
