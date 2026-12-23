#pragma once
#include <bit>
#include <span>

// Stars for items whose extra legendary effects sit on tier 2-5 attach points the game does not know (LEO's
// ap_Legendary_2..5). The game itself only ever finds one legendary mod per item.
namespace fusionhud::legendarycount {
    // One enabled, non-collection OMOD attached to an item.
    struct Attached {
        int extraSlot{};       // the tier 2-5 its attach point is, 0 for any other attach point
        bool legendaryFlag{};  // OMOD record flag 0x10, the game's own legendary mark
        bool hasProperties{};
    };

    // The star the mod fills: its tier on an extra slot when it carries an effect (a property-less mod there is
    // LEO's "No Legendary Effect" choice), 1 elsewhere when the game would call it legendary, else none.
    constexpr int StarSlot(const Attached& mod) {
        if (mod.extraSlot >= 2 && mod.extraSlot <= 5) return mod.hasProperties ? mod.extraSlot : 0;
        return mod.legendaryFlag ? 1 : 0;
    }

    // One star per filled slot, or -1 when no extra slot is filled: the item is then the game's own (one star).
    inline int Stars(std::span<const Attached> mods) {
        unsigned filled = 0;
        for (const auto& mod : mods)
            if (const int slot = StarSlot(mod)) filled |= 1u << slot;
        return (filled & ~0b11u) ? std::popcount(filled) : -1;
    }
}
