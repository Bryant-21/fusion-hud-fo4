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
    // Each slot has its own owner (0: InspectCard's lock hint, 1: the workbench list, 2: Scrap All Junk, 3: the providers'
    // workbench hints); the row shows every slot.
    inline constexpr int kExtraSlots = 4;
    // UI thread; `press(index)` runs on the UI thread when a hint is clicked. True while the mirror draws or a message
    // box is up: the caller then hides its own bar.
    bool SetExtraHints(std::vector<hintbar::ExtraHint> hints, void (*press)(int index), int slot = 0);
    // Any thread: what the other slots show.
    std::vector<hintbar::ExtraHint> ExtraHintsBeside(int slot);
    // Any thread.
    std::vector<std::uint32_t> StockPads();
    // Any thread: the stock hints' keycaps ("R").
    std::vector<std::string> StockKeys();
    // Any thread.
    std::string SavePrompt();
    // Any thread.
    void SetWorkbenchPlace(bool on);
    void Install();
}
