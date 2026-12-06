#pragma once
#include "core/HintBarMirror.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace fusionhud::buttonbar {
    // Any thread. The mirror stays off while FusionHUD's own screen over `menu` draws hints, until the menu closes.
    void OwnHints(std::string_view menu, bool own);
    // Any thread.
    std::uint64_t HintSignature();
    // UI thread; `press(index)` runs on the UI thread when a hint is clicked. True while the mirror draws: the caller then
    // hides its own bar, so the Pip-Boy shows one row.
    bool SetExtraHints(std::vector<hintbar::ExtraHint> hints, void (*press)(int index));
    // Any thread.
    std::vector<std::uint32_t> StockPads();
    // Any thread.
    std::string SavePrompt();
    // Any thread.
    void SetWorkbenchPlace(bool on);
    void Install();
}
