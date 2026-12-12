#pragma once
#include "pipboy/core/ItemClass.h"

namespace fusionhud::aiduse {
enum class Verb { kUse, kEat, kDrink };

// Water and Nuka-Cola carry the ALCH food flag too, so the drink keywords win.
inline Verb VerbOf(const pipboy::core::ItemFacts& facts)
{
    if (facts.hasDrinkKeyword || facts.hasNukaColaKeyword) return Verb::kDrink;
    if (facts.isFood || facts.hasFoodKeyword) return Verb::kEat;
    return Verb::kUse;
}

struct Press {
    float value{}, heldSecs{};
    bool actionTaken{}, inQuickContainer{}, grabbing{};
};

// The release ReadyWeaponHandler::HandleEvent spends on a reload, or on playing a holotape under the crosshair. A
// grabbed item keeps R's throw.
inline bool UsesOnRelease(const Press& press)
{
    return press.value == 0 && press.heldSecs >= 0 && !press.actionTaken && !press.inQuickContainer && !press.grabbing;
}
}
