#pragma once
#include "fusionhud/HudExtras.h"
#include "core/InventoryRows.h"
#include "transfer/core/IconClass.h"
#include "hud/UiText.h"

#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace fusionhud::hovercard {
    using Component = fusionui::screens::hud::HoverComponent;

    inline std::string Label(const Component& component) {
        return component.count > 1 ? component.name + " (" + std::to_string(component.count) + ")" : component.name;
    }

    template <class Measure>
    std::vector<std::vector<std::size_t>> Lines(std::span<const Component> components, float width, float tag, float gap,
                                                Measure&& measure) {
        std::vector<std::vector<std::size_t>> lines;
        float used = 0;
        for (std::size_t i = 0; i < components.size(); ++i) {
            const float size = measure(Label(components[i])) + (components[i].tagged ? tag : 0);
            if (lines.empty() || used + gap + size > width) {
                lines.push_back({i});
                used = size;
            } else {
                lines.back().push_back(i);
                used += gap + size;
            }
        }
        return lines;
    }

    struct Stat {
        std::string label, value, icon;
    };
    // Condition is a meter, not a row.
    inline std::vector<Stat> Stats(float damage, float armor, float weight, int value) {
        using fusionui::core::inventory::FormatNumber;
        std::vector<Stat> rows;
        if (damage >= 0) rows.push_back({fusionhud::i18n::Text("$dmg", "Damage"), FormatNumber(damage, 0), "damage.ballistic"});
        if (armor >= 0) rows.push_back({fusionhud::i18n::Text("$FusionHUD_Armor", "Armor"), FormatNumber(armor, 0), "resist.ballistic"});
        if (weight >= 0) rows.push_back({fusionhud::i18n::Text("$wt", "Weight"), FormatNumber(weight), "item.weight"});
        if (value >= 0) rows.push_back({fusionhud::i18n::Text("$val", "Value"), std::to_string(value), "currency.caps"});
        return rows;
    }

    inline bool StatsCardShown(bool enabled, float weight, int value, float condition = -1, float damage = -1, float armor = -1) {
        return enabled && (weight >= 0 || value >= 0 || condition >= 0 || damage >= 0 || armor >= 0);
    }

    inline const char* GlyphIcon(int glyph) {
        using G = transfer::iconclass::Glyph;
        if (glyph < 0) return "item.type.misc";
        switch (static_cast<G>(glyph)) {
            case G::Pistol: case G::Energy: return "item.type.pistol";
            case G::Weapon: case G::Rifle: case G::Shotgun: case G::Bow: return "item.type.rifle";
            case G::Heavy: case G::Launcher: return "item.type.heavy";
            case G::Blade: case G::Blunt: return "item.type.melee";
            case G::Fist: return "item.type.unarmed";
            case G::Grenade: case G::Mine: return "item.type.thrown";
            case G::Apparel: case G::Armor: case G::PowerArmor: case G::Gloves: case G::Ring: case G::Backpack:
            case G::ArmorArm: case G::ArmorLeg: case G::Jumpsuit: case G::Eyewear: case G::Mask: return "item.type.apparel";
            case G::Hat: case G::Helmet: return "item.type.helmet";
            case G::Medicine: case G::Syringe: case G::RadAway: return "item.type.stimpak";
            case G::Pills: case G::Inhaler: return "item.type.chem";
            case G::Food: case G::Meat: case G::Produce: case G::Packaged: case G::Cooked: return "item.type.food";
            case G::Drink: case G::Water: case G::Soda: case G::Alcohol: return "item.type.drink";
            case G::Ammo: case G::Shells: case G::Cell: case G::Missile: case G::Arrow: case G::FusionCore: return "item.type.ammo";
            case G::Book: case G::Magazine: case G::Note: case G::Plan: return "item.type.book";
            case G::Holotape: return "item.type.holotape";
            case G::Junk: case G::Mod: case G::Material: return "item.junk";
            case G::Currency: return "currency.caps";
            // No pack has key or lockpick art: each game's padlock.
            case G::Key: case G::Keycard: case G::BobbyPin: return "item.locked";
            case G::Bobblehead: return "reward.vaultboy";
            case G::Star: return "legendary.star";
            case G::Device: return "camp.category.power";
            default: return "item.type.misc";
        }
    }
}
