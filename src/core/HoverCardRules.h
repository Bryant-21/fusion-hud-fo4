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
    std::string Joined(std::span<const Component> components, float width, Measure&& measure) {
        std::string text;
        for (std::size_t i = 0; i < components.size(); ++i) {
            const auto next = (text.empty() ? "" : text + ", ") + Label(components[i]);
            if (measure(i + 1 < components.size() ? next + "..." : next) > width) return text.empty() ? text : text + "...";
            text = next;
        }
        return text;
    }

    struct Stat {
        std::string label, value, icon;
    };
    // < 0 or empty leaves a row out.
    struct Facts {
        float damage = -1, armor = -1, weight = -1;
        int value = -1;
        bool valuePerWeight = false;
        std::string ammo;
        int ammoCount = -1;
        std::vector<Component> components;
    };
    inline Facts FactsOf(const fusionui::screens::hud::ItemHover& item) {
        return {item.damage, item.armor, item.weight, item.value, item.valuePerWeight, item.ammo, item.ammoCount, item.components};
    }
    inline Facts FactsOf(const fusionui::screens::hud::LootRow& row, bool valuePerWeight) {
        return {row.damage, row.armor, row.weight, row.value, valuePerWeight, row.ammo, row.ammoCount};
    }
    inline std::vector<Stat> Stats(const Facts& item) {
        using fusionui::core::inventory::FormatNumber;
        std::vector<Stat> rows;
        if (item.damage >= 0) rows.push_back({fusionhud::i18n::Text("$FusionHUD_CardDamage", "Damage"), FormatNumber(item.damage, 0), "damage.ballistic"});
        if (item.armor >= 0) rows.push_back({fusionhud::i18n::Text("$FusionHUD_Armor", "Armor"), FormatNumber(item.armor, 0), "resist.ballistic"});
        if (!item.ammo.empty() && item.ammoCount >= 0) rows.push_back({item.ammo, std::to_string(item.ammoCount), "item.type.ammo"});
        for (const auto& part : item.components) rows.push_back({part.name, std::to_string(part.count), part.tagged ? "item.tagged" : ""});
        if (item.weight >= 0) rows.push_back({fusionhud::i18n::Text("$wt", "Weight"), FormatNumber(item.weight), "item.weight"});
        if (item.value >= 0) rows.push_back({fusionhud::i18n::Text("$val", "Value"), std::to_string(item.value), "currency.caps"});
        if (item.valuePerWeight && item.weight > 0 && item.value >= 0)
            rows.push_back({fusionhud::i18n::Text("$FusionHUD_ValuePerWeight", "Value per Weight"),
                            fusionui::core::inventory::ValuePerWeight(item.value, item.weight), "currency.caps"});
        return rows;
    }

    inline std::vector<Stat> Rows(bool stats, const Facts& item, std::span<const std::pair<std::string, std::string>> more) {
        if (!stats) return Stats({.components = item.components});
        auto rows = Stats(item);
        for (const auto& [label, value] : more) rows.push_back({label, value, {}});
        return rows;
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
