#pragma once
#include <cstdint>

namespace fusionhud::pipboy::core {
constexpr std::uint32_t kArmorBit = 0x10000;
constexpr std::uint32_t kFoodDrinkBit = 0x40000;
// Engine BIPED_OBJECT 11..15 = CK slots 41..45: armor torso, left/right arm, left/right leg.
constexpr std::uint32_t kArmorSlotMask = 0xF800;

struct ItemFacts {
    bool isArmor{};
    std::uint32_t bipedSlots{};
    bool isPowerArmor{};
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
    // Power armor helmets sit on head slots and the stored-frame item on slot 59, so both go by kind.
    if (facts.isArmor && ((facts.bipedSlots & kArmorSlotMask) || facts.isPowerArmor)) bits |= kArmorBit;
    if (facts.isAlchemy && (facts.isFood || facts.hasFoodKeyword || facts.hasDrinkKeyword ||
                            facts.hasNukaColaKeyword))
        bits |= kFoodDrinkBit;
    return bits;
}
}
