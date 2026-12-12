#pragma once
#include "GameIDs.h"

namespace fusionhud::lists {
    // Both runtimes store WORD stack indices; CommonLib's byte declaration truncates copies.
    struct InventoryEntry {
        RE::InventoryInterface::Handle invHandle{0xFFFFFFFF};
        RE::BSTSmallArray<std::uint16_t, 4> stackIndex;

        const RE::InventoryUserUIInterfaceEntry& Native() const {
            return reinterpret_cast<const RE::InventoryUserUIInterfaceEntry&>(*this);
        }
    };
    static_assert(sizeof(InventoryEntry) == sizeof(RE::InventoryUserUIInterfaceEntry));
    static_assert(offsetof(InventoryEntry, stackIndex) == 8);

    inline auto& InventoryEntries(RE::InventoryUserUIInterface& inventory) {
        return reinterpret_cast<RE::BSTArray<InventoryEntry>&>(inventory.stackedEntries);
    }

    // An entry taken out of the array: the array's own clear runs no destructor that would release its inventory agent.
    inline void ReleaseHandle(InventoryEntry& entry) {
        static REL::Relocation<void (*)(RE::InventoryInterface::Handle*)> release{ids::Favorites::ReleaseHandle};
        release(&entry.invHandle);
        entry.invHandle.id = 0xFFFFFFFF;
    }
}
