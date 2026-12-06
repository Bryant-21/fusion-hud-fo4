#pragma once
#include <cstdint>

namespace fusionhud::arealoot {
    // Quick loot's UpdateInventoryInterface (lists/QuickLoot.cpp), in the provider phases: 0 before each update, 1 when the
    // entries are about to be rebuilt, 2 once they were.
    void QuickLootUpdate(void* model, const void* target, std::int32_t phase);
    bool QuickLootTake(void* model);
    float Distance();
    void Install();
    void BeforeLoad();
}
