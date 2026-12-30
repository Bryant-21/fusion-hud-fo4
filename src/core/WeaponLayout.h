#pragma once
#include "core/HudLayout.h"

// Layout pieces FusionFramework has no id for: another id would resize the Layout its DLL hands to installed mods. They
// are saved beside other mods' elements.
namespace fusionhud::weaponlayout {
    namespace hl = fusionui::core::hudlayout;
    enum class Slot { Condition, Picture, Activate, ItemCard, ModePrompts, Details };
    struct Entry {
        Slot slot;
        const char* key;
        const char* id;
        const char* label;
        hl::Id parent;  // the piece it was part of; None: it had a fixed place
    };
    inline constexpr std::array entries{
        Entry{Slot::Condition, "FusionHUD.weapon_condition", "weapon_condition", "Weapon condition", hl::Id::Weapon},
        Entry{Slot::Picture, "FusionHUD.equipped_weapon", "equipped_weapon", "Equipped weapon", hl::Id::Weapon},
        Entry{Slot::Activate, "FusionHUD.activate_prompt", "activate_prompt", "Activate prompt", hl::Id::Hold},
        Entry{Slot::ItemCard, "FusionHUD.item_card", "item_card", "Item info card", hl::Id::Loot},
        Entry{Slot::ModePrompts, "FusionHUD.mode_prompts", "mode_prompts", "Placement & riding buttons", hl::Id::None},
        Entry{Slot::Details, "FusionHUD.weapon_details", "weapon_details", "Weapon name and fire mode", hl::Id::Weapon}};

    // Layouts saved before a piece existed: it starts where the one it was part of is.
    inline void Inherit(hl::ExtLayout& elements, const hl::Layout& own) {
        for (const auto& entry : entries) elements.try_emplace(entry.key, own[entry.parent]);
    }

    inline hl::ExtLayout Preset(const hl::cfg::Document& doc, hl::Family family, std::string_view name, const hl::Layout& own) {
        auto elements = hl::ReadExt(doc, family, name);
        Inherit(elements, own);
        return elements;
    }
}
