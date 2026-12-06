#pragma once
#include "fusionhud/Abi.h"

// Main thread.
namespace fusionhud::repair {
    void Install();
    void Show(const char* provider, const FUSIONHUD_RepairFrame* frame);
    void Hide(const char* provider);
    // kPreLoadGame: the window closes and its provider hears "closed".
    void BeforeLoad();
}
