#pragma once
#include <cstdint>
#include <vector>

namespace fusionhud::arealoot {
    // Quick loot's UpdateInventoryInterface (lists/QuickLoot.cpp), in the provider phases: 0 before each update, 1 when the
    // entries are about to be rebuilt, 2 once they were.
    void QuickLootUpdate(void* model, const void* target, std::int32_t phase);
    bool QuickLootTake(void* model);
    // Every corpse's stacks a stacked quick-loot row merges; empty for a row of its own.
    std::vector<RE::BSTSmartPointer<RE::BGSInventoryItem::Stack>> QuickLootStacks(const RE::InventoryUserUIInterfaceEntry& entry);
    float Distance();
    void Install();
    void BeforeLoad();
}
