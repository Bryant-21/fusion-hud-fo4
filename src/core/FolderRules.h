#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "hud/UiText.h"
#include "transfer/core/IconClass.h"

// interface/FusionInventoryList.as Folders mirrors Project.
namespace fusionhud::lists::folders {
    // The built-in part's order is the folder order.
    enum class Folder : int {
        Guns, Energy, Heavy, Melee, Unarmed, Grenades, Mines,
        PowerArmor, Armor, Clothing, Headwear, Accessories,
        Food, Drinks, Alcohol, Chems, Medicine,
        Notes, Holotapes, Keys, Magazines, Bobbleheads, Collectibles,
        Pistols, Rifles, Shotguns, Blades, Blunt, Uniques, DogArmor, SuperMutant, Settings, Devices, Valuables, Ammo, Trash,
        Other, Games, Resources, Scrap, Bottles, Currency, Mods, FusionCores, Ballistic, Shells, Cannon, Missiles,
        None
    };

    inline bool Has(std::span<const std::string_view> keywords, std::string_view keyword) { return std::ranges::find(keywords, keyword) != keywords.end(); }

    inline Folder BuiltIn(int glyph, std::span<const std::string_view> keywords) {
        using G = transfer::iconclass::Glyph;
        if (glyph < 0) return Folder::None;
        switch (static_cast<G>(glyph)) {
            // The Alien Blaster carries no laser or plasma keyword, only its own.
            case G::Weapon: case G::Pistol: case G::Rifle: case G::Shotgun: case G::Bow:
                return Has(keywords, "WeaponTypeAlienBlaster") ? Folder::Energy : Folder::Guns;
            case G::Energy: return Folder::Energy;
            case G::Heavy: case G::Launcher: return Folder::Heavy;
            case G::Blade: case G::Blunt: return Folder::Melee;
            case G::Fist: return Folder::Unarmed;
            case G::Grenade: return Folder::Grenades;
            case G::Mine: return Folder::Mines;
            case G::PowerArmor: return Folder::PowerArmor;
            case G::Armor: case G::ArmorArm: case G::ArmorLeg: return Folder::Armor;
            case G::Apparel: case G::Jumpsuit: return Folder::Clothing;
            case G::Hat: case G::Helmet: case G::Mask: return Folder::Headwear;
            case G::Eyewear: case G::Gloves: case G::Ring: case G::Backpack: return Folder::Accessories;
            case G::Food: case G::Meat: case G::Produce: case G::Packaged: case G::Cooked: return Folder::Food;
            case G::Drink: case G::Soda: case G::Water: return Folder::Drinks;
            case G::Alcohol: return Folder::Alcohol;
            // Rad-X, Addictol, Antibiotics and the cures carry ObjectTypeChem like Jet; only Jet's kind carries CA_ObjType_ChemBad.
            case G::Syringe: case G::Pills: case G::Inhaler: return Has(keywords, "CA_ObjType_ChemBad") ? Folder::Chems : Folder::Medicine;
            case G::Medicine: case G::RadAway: return Folder::Medicine;
            case G::Note: case G::Plan: return Folder::Notes;
            case G::Holotape: return Folder::Holotapes;
            case G::Key: case G::Keycard: return Folder::Keys;
            case G::Magazine: return Folder::Magazines;
            case G::Bobblehead: return Folder::Bobbleheads;
            case G::Star: return Folder::Collectibles;
            case G::Misc: return Has(keywords, "FeaturedItem") ? Folder::Collectibles : Folder::None;
            default: return Folder::None;
        }
    }

    inline constexpr std::pair<std::string_view, Folder> kFisGroups[]{
        {"grenades", Folder::Grenades}, {"mines", Folder::Mines}, {"melee_generic", Folder::Melee}, {"fist", Folder::Unarmed},
        {"blunt", Folder::Blunt}, {"blade", Folder::Blades}, {"pistols", Folder::Pistols}, {"shotguns", Folder::Shotguns},
        {"rifles", Folder::Rifles}, {"heavies", Folder::Heavy}, {"uniques", Folder::Uniques}, {"clothes", Folder::Clothing},
        {"armors", Folder::Armor}, {"powerarmors", Folder::PowerArmor}, {"dogs", Folder::DogArmor}, {"supermutants", Folder::SuperMutant},
        {"meds", Folder::Medicine}, {"drugs", Folder::Chems}, {"settings", Folder::Settings}, {"devices", Folder::Devices},
        {"foods", Folder::Food}, {"drinks", Folder::Drinks}, {"alcs", Folder::Alcohol}, {"valuables", Folder::Valuables},
        {"bobbleheads", Folder::Bobbleheads}, {"mags", Folder::Magazines}, {"ammo", Folder::Ammo}, {"keys", Folder::Keys},
        {"trash", Folder::Trash}, {"misc_other", Folder::Other}, {"notes", Folder::Notes}, {"holos", Folder::Holotapes},
        {"games", Folder::Games}, {"resources", Folder::Resources}, {"junk_scraps", Folder::Scrap}, {"junk_bottles", Folder::Bottles},
        {"junk_currency", Folder::Currency}, {"mods", Folder::Mods}, {"fusioncores", Folder::FusionCores}, {"ammo_caliber", Folder::Ballistic},
        {"ammo_shells", Folder::Shells}, {"ammo_energy", Folder::Energy}, {"ammo_cannon", Folder::Cannon}, {"ammo_missiles", Folder::Missiles},
        {"ammo_other", Folder::Other},
    };

    inline std::string Name(Folder folder) {
        using fusionhud::i18n::Text;
        switch (folder) {
            case Folder::Guns: return Text("$FusionHUD_FolderGuns", "Guns");
            case Folder::Energy: return Text("$FusionHUD_FolderEnergy", "Energy");
            case Folder::Heavy: return Text("$FusionHUD_FolderHeavy", "Heavy");
            case Folder::Melee: return Text("$FusionHUD_FolderMelee", "Melee");
            case Folder::Unarmed: return Text("$FusionHUD_FolderUnarmed", "Unarmed");
            case Folder::Grenades: return Text("$FusionHUD_FolderGrenades", "Grenades");
            case Folder::Mines: return Text("$FusionHUD_FolderMines", "Mines");
            case Folder::PowerArmor: return Text("$FusionHUD_FolderPowerArmor", "Power Armor");
            case Folder::Armor: return Text("$FusionHUD_FolderArmor", "Armor");
            case Folder::Clothing: return Text("$FusionHUD_FolderClothing", "Clothing");
            case Folder::Headwear: return Text("$FusionHUD_FolderHeadwear", "Headwear");
            case Folder::Accessories: return Text("$FusionHUD_FolderAccessories", "Accessories");
            case Folder::Food: return Text("$FusionHUD_FolderFood", "Food");
            case Folder::Drinks: return Text("$FusionHUD_FolderDrinks", "Drinks");
            case Folder::Alcohol: return Text("$FusionHUD_FolderAlcohol", "Alcohol");
            case Folder::Chems: return Text("$FusionHUD_FolderChems", "Chems");
            case Folder::Medicine: return Text("$FusionHUD_FolderMedicine", "Medicine");
            case Folder::Notes: return Text("$FusionHUD_FolderNotes", "Notes");
            case Folder::Holotapes: return Text("$FusionHUD_FolderHolotapes", "Holotapes");
            case Folder::Keys: return Text("$FusionHUD_FolderKeys", "Keys");
            case Folder::Magazines: return Text("$FusionHUD_FolderMagazines", "Magazines");
            case Folder::Bobbleheads: return Text("$FusionHUD_FolderBobbleheads", "Bobbleheads");
            case Folder::Collectibles: return Text("$FusionHUD_FolderCollectibles", "Collectibles");
            case Folder::Pistols: return Text("$FusionHUD_FolderPistols", "Pistols");
            case Folder::Rifles: return Text("$FusionHUD_FolderRifles", "Rifles");
            case Folder::Shotguns: return Text("$FusionHUD_FolderShotguns", "Shotguns");
            case Folder::Blades: return Text("$FusionHUD_FolderBlades", "Blades");
            case Folder::Blunt: return Text("$FusionHUD_FolderBlunt", "Blunt");
            case Folder::Uniques: return Text("$FusionHUD_FolderUniques", "Uniques");
            case Folder::DogArmor: return Text("$FusionHUD_FolderDogArmor", "Dog Armor");
            case Folder::SuperMutant: return Text("$FusionHUD_FolderSuperMutant", "Super Mutant");
            case Folder::Settings: return Text("$FusionHUD_FolderSettings", "Settings");
            case Folder::Devices: return Text("$FusionHUD_FolderDevices", "Devices");
            case Folder::Valuables: return Text("$FusionHUD_FolderValuables", "Valuables");
            case Folder::Ammo: return Text("$FusionHUD_FolderAmmo", "Ammo");
            case Folder::Trash: return Text("$FusionHUD_FolderTrash", "Trash");
            case Folder::Other: return Text("$FusionHUD_FolderOther", "Other");
            case Folder::Games: return Text("$FusionHUD_FolderGames", "Games");
            case Folder::Resources: return Text("$FusionHUD_FolderResources", "Resources");
            case Folder::Scrap: return Text("$FusionHUD_FolderScrap", "Scrap");
            case Folder::Bottles: return Text("$FusionHUD_FolderBottles", "Bottles");
            case Folder::Currency: return Text("$FusionHUD_FolderCurrency", "Currency");
            case Folder::Mods: return Text("$FusionHUD_FolderMods", "Mods");
            case Folder::FusionCores: return Text("$FusionHUD_FolderFusionCores", "Fusion Cores");
            case Folder::Ballistic: return Text("$FusionHUD_FolderBallistic", "Ballistic");
            case Folder::Shells: return Text("$FusionHUD_FolderShells", "Shells");
            case Folder::Cannon: return Text("$FusionHUD_FolderCannon", "Cannon");
            case Folder::Missiles: return Text("$FusionHUD_FolderMissiles", "Missiles");
            case Folder::None: break;
        }
        return {};
    }

    inline std::string Readable(std::string_view id) {
        std::string out(id);
        bool start = true;
        for (auto& c : out) {
            if (c == '_' || c == '-') c = ' ';
            else if (start && c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
            start = c == ' ';
        }
        return out;
    }

    // Folders are told apart by name, so a FIS group and a built-in folder with one name are one folder.
    struct Assigned {
        std::string name;
        int order{};
        bool operator==(const Assigned&) const = default;
    };
    inline constexpr int kBuiltInOrder = 1000;

    inline Assigned Assign(int group, std::string_view groupId, Folder builtIn) {
        if (group > 0 && !groupId.empty()) {
            const auto known = std::ranges::find(kFisGroups, groupId, &std::pair<std::string_view, Folder>::first);
            return {known != std::end(kFisGroups) ? Name(known->second) : Readable(groupId), group};
        }
        if (builtIn == Folder::None) return {};
        return {Name(builtIn), kBuiltInOrder + static_cast<int>(builtIn)};
    }

    struct Item {
        std::string folder;
        int order{};
    };
    enum class Kind : std::uint8_t { Item, Folder, Back };
    // An item row's index is its item's; a folder row's is its first item's and `count` its items.
    struct Row {
        Kind kind{};
        std::size_t index{};
        std::string folder;
        std::size_t count{};
        bool operator==(const Row&) const = default;
    };

    inline std::vector<Row> Project(std::span<const Item> items, std::string_view open, bool last, bool searching) {
        std::vector<Row> rows;
        const auto flat = [&] {
            rows.clear();
            for (std::size_t i = 0; i < items.size(); ++i) rows.push_back({Kind::Item, i});
            return rows;
        };
        if (searching) return flat();
        if (!open.empty() && std::ranges::any_of(items, [&](const Item& item) { return item.folder == open; })) {
            rows.push_back({Kind::Back, 0, std::string(open)});
            for (std::size_t i = 0; i < items.size(); ++i)
                if (items[i].folder == open) rows.push_back({Kind::Item, i});
            return rows;
        }
        struct Found {
            std::string_view name;
            int order;
            std::size_t first, count;
        };
        std::vector<Found> found;
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (items[i].folder.empty()) continue;
            const auto at = std::ranges::find(found, std::string_view(items[i].folder), &Found::name);
            if (at == found.end()) found.push_back({items[i].folder, items[i].order, i, 1});
            else {
                at->order = std::min(at->order, items[i].order);
                ++at->count;
            }
        }
        if (found.size() < 2) return flat();
        std::ranges::sort(found, [](const Found& a, const Found& b) { return a.order != b.order ? a.order < b.order : a.name < b.name; });
        std::vector<Row> folderRows, loose;
        for (const auto& folder : found) folderRows.push_back({Kind::Folder, folder.first, std::string(folder.name), folder.count});
        for (std::size_t i = 0; i < items.size(); ++i)
            if (items[i].folder.empty()) loose.push_back({Kind::Item, i});
        rows = last ? loose : folderRows;
        const auto& rest = last ? folderRows : loose;
        rows.insert(rows.end(), rest.begin(), rest.end());
        return rows;
    }
}
