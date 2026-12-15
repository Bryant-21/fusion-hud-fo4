#pragma once
#include "core/HudLayout.h"

namespace fusionhud::weaponlayout {
    namespace hl = fusionui::core::hudlayout;
    enum class Slot { Condition, Picture };
    struct Entry {
        Slot slot;
        const char* key;
        const char* id;
        const char* label;
    };
    inline constexpr std::array entries{
        Entry{Slot::Condition, "FusionHUD.weapon_condition", "weapon_condition", "Weapon condition"},
        Entry{Slot::Picture, "FusionHUD.equipped_weapon", "equipped_weapon", "Equipped weapon"}};

    // Layouts saved before these parts existed: both start where the weapon group is.
    inline void Inherit(hl::ExtLayout& elements, hl::Transform weapon) {
        for (const auto& entry : entries) elements.try_emplace(entry.key, weapon);
    }

    inline hl::ExtLayout Preset(const hl::cfg::Document& doc, hl::Family family, std::string_view name, const hl::Layout& own) {
        auto elements = hl::ReadExt(doc, family, name);
        Inherit(elements, own[hl::Id::Weapon]);
        return elements;
    }
}
