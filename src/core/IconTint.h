#pragma once
#include "transfer/core/IconClass.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

// Colour sets load from Data/F4SE/Plugins/FusionHUD/ColorSets/<name>.toml.
namespace fusionhud::icontint {
    using transfer::iconclass::Glyph;

    inline bool Colored(std::string_view setting) { return setting != "monochrome"; }

    // The Default set, following FallUI's category hues (its ColorSets/Default.xml and Simple.xml). Each family keeps a
    // CIELAB distance of 25+ from every other; shades step within a family. 0xRRGGBB.
    namespace color {
        inline constexpr std::uint32_t kBallistic = 0x7db1d0, kEnergy = 0x99bbff, kHeavy = 0x6c9cc1, kMelee = 0x8cbed7,
                                       kUnarmed = 0x7fc0e0, kExplosive = 0x80aadf, kBow = 0x85b7c8;
        inline constexpr std::uint32_t kAid = 0xff6666, kRadAway = 0xf58994;
        inline constexpr std::uint32_t kChem = 0xb169f1;
        inline constexpr std::uint32_t kFood = 0xc57a50;
        inline constexpr std::uint32_t kDrink = 0x50d8c8, kNuka = 0x3de8e0;
        inline constexpr std::uint32_t kAlcohol = 0xfe9b36;
        inline constexpr std::uint32_t kAmmo = 0xaca13a, kAmmoHeavy = 0x9aa040;
        inline constexpr std::uint32_t kClothing = 0xffe196, kUnderArmor = 0xf7c57e, kArmor = 0x5787f3, kPowerArmor = 0xbea1bb;
        inline constexpr std::uint32_t kJunk = 0xa79c85, kMisc = 0xbbaa8a;
        inline constexpr std::uint32_t kNote = 0xf2f2f2, kHolotape = 0xe5e3e1;
        inline constexpr std::uint32_t kKey = 0xffc72b, kValuable = 0xf8c641;
    }

    enum class Category : std::uint8_t {
        WeaponRanged, WeaponEnergy, WeaponHeavy, WeaponMelee, WeaponUnarmed, WeaponBow, Explosives,
        Medical, MedicRadAway, Chems, Food, Drink, DrinkNuka, DrinkAlcohol, Ammo, AmmoHeavy,
        Clothes, UnderArmor, Armor, PowerArmor, Junk, Misc, Note, Holotape, Key, Valuable,
    };
    inline constexpr std::size_t kCategories = static_cast<std::size_t>(Category::Valuable) + 1;
    inline constexpr std::array<std::string_view, kCategories> kNames{
        "WeaponRanged", "WeaponEnergy", "WeaponHeavy", "WeaponMelee", "WeaponUnarmed", "WeaponBow", "Explosives",
        "Medical", "MedicRadAway", "Chems", "Food", "Drink", "DrinkNuka", "DrinkAlcohol", "Ammo", "AmmoHeavy",
        "Clothes", "UnderArmor", "Armor", "PowerArmor", "Junk", "Misc", "Note", "Holotape", "Key", "Valuable"};
    using Palette = std::array<std::uint32_t, kCategories>;
    inline constexpr Palette kDefault{
        color::kBallistic, color::kEnergy, color::kHeavy, color::kMelee, color::kUnarmed, color::kBow, color::kExplosive,
        color::kAid, color::kRadAway, color::kChem, color::kFood, color::kDrink, color::kNuka, color::kAlcohol, color::kAmmo,
        color::kAmmoHeavy, color::kClothing, color::kUnderArmor, color::kArmor, color::kPowerArmor, color::kJunk, color::kMisc,
        color::kNote, color::kHolotape, color::kKey, color::kValuable};

    inline std::optional<Category> CategoryOf(int glyph) {
        using enum Category;
        if (glyph < 0) return std::nullopt;
        switch (static_cast<Glyph>(glyph)) {
            case Glyph::Weapon: case Glyph::Pistol: case Glyph::Rifle: case Glyph::Shotgun: return WeaponRanged;
            case Glyph::Heavy: case Glyph::Launcher: return WeaponHeavy;
            case Glyph::Energy: return WeaponEnergy;
            case Glyph::Blade: case Glyph::Blunt: return WeaponMelee;
            case Glyph::Fist: return WeaponUnarmed;
            case Glyph::Bow: return WeaponBow;
            case Glyph::Grenade: case Glyph::Mine: return Explosives;
            case Glyph::Medicine: return Medical;
            case Glyph::RadAway: return MedicRadAway;
            case Glyph::Syringe: case Glyph::Pills: case Glyph::Inhaler: return Chems;
            case Glyph::Food: case Glyph::Meat: case Glyph::Produce: case Glyph::Packaged: case Glyph::Cooked: return Food;
            case Glyph::Drink: case Glyph::Water: return Drink;
            case Glyph::Soda: return DrinkNuka;
            case Glyph::Alcohol: return DrinkAlcohol;
            case Glyph::Ammo: case Glyph::Shells: case Glyph::Arrow: return Ammo;
            case Glyph::Cell: case Glyph::Missile: case Glyph::FusionCore: return AmmoHeavy;
            case Glyph::Apparel: case Glyph::Hat: case Glyph::Eyewear: case Glyph::Mask: case Glyph::Gloves: case Glyph::Ring:
            case Glyph::Backpack: return Clothes;
            case Glyph::Jumpsuit: return UnderArmor;
            case Glyph::Armor: case Glyph::Helmet: case Glyph::ArmorArm: case Glyph::ArmorLeg: return Armor;
            case Glyph::PowerArmor: return PowerArmor;
            case Glyph::Junk: case Glyph::Mod: case Glyph::Material: return Junk;
            case Glyph::Misc: case Glyph::Device: return Misc;
            case Glyph::Book: case Glyph::Magazine: case Glyph::Note: case Glyph::Plan: return Note;
            case Glyph::Holotape: return Holotape;
            case Glyph::Key: case Glyph::Keycard: case Glyph::BobbyPin: return Key;
            case Glyph::Bobblehead: case Glyph::Currency: case Glyph::Star: return Valuable;
        }
        return Misc;
    }

    inline std::optional<std::uint32_t> Color(int glyph, const Palette& palette = kDefault) {
        const auto category = CategoryOf(glyph);
        if (!category) return std::nullopt;
        return palette[static_cast<std::size_t>(*category)];
    }
}
