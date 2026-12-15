#pragma once
#include <cstdint>

namespace fusionhud::pipboy::core {
constexpr std::uint32_t kArmorBit = 0x10000;
constexpr std::uint32_t kFoodDrinkBit = 0x40000;

struct ItemFacts {
    bool armorPiece{};  // iconclass::ArmorPiece
    bool isAlchemy{};
    bool isFood{};
    bool hasFoodKeyword{};
    bool hasDrinkKeyword{};
    bool hasNukaColaKeyword{};
    bool hasChemKeyword{};
};

// Vanilla bits are never cleared here; the AS3 side decides which vanilla bit to hide, and only for a tab it injected
// (B21InvRules.rewriteEntryFlag). NEW (0x80000) is applied by AS3 from root.B21TFA.getNewItems().
inline std::uint32_t ClassifyBits(const ItemFacts& facts)
{
    std::uint32_t bits = 0;
    if (facts.armorPiece) bits |= kArmorBit;
    if (facts.isAlchemy && (facts.isFood || facts.hasFoodKeyword || facts.hasDrinkKeyword ||
                            facts.hasNukaColaKeyword))
        bits |= kFoodDrinkBit;
    return bits;
}
}
