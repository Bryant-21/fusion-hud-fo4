#pragma once
// A weapon property shows under its name, its sign flipped where the stat reads the other way (more cone degrees is
// less Hip-Fire Accuracy); a property without a name is not shown.
#include "fusionui/screens/Inventory.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace fusionhud::inspect {
    struct ModProperty {
        std::uint32_t target{};  // BGSMod::Property::WEAPON / ARMOR
        std::uint32_t op{};      // BGSMod::Property::OP: 0 set, 1 mul+add (a form: remove), 2 add
        std::uint32_t type{};    // BGSMod::Property::TYPE: 0 int, 1 float, 2 bool, 3 string, 4 form, 5 enum, 6 pair
        double value{};          // a number, or a pair's value
        std::string name;        // a form's name; a pair's actor value (a damage type's resistance)
    };

    // DynamicModDescription_mc shows one row of six.
    inline constexpr std::size_t kMaxModEffects = 6;

    [[nodiscard]] std::vector<fusionui::screens::ModEffect> ModEffects(bool armor, std::span<const ModProperty> properties);
}
