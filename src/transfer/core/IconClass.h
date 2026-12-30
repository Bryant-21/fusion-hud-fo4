#pragma once
#include <algorithm>
#include <iterator>
#include <cstdint>
#include <span>
#include <string_view>
#include <utility>

// Glyph ids are shared with BACUP resources/shared/inventory_icons/catalog.json and
// B21InventoryIcon.as; append only.
namespace fusionhud::transfer::iconclass {
enum class Glyph : std::uint32_t {
    Misc, Weapon, Apparel, Medicine, Food, Drink, Armor, PowerArmor, Ammo, Junk, Mod, Book, Holotape,
    Pistol, Rifle, Shotgun, Heavy, Launcher, Energy, Blade, Blunt, Fist, Bow, Grenade, Mine,
    Shells, Cell, Missile, Arrow, FusionCore,
    Hat, Helmet, Eyewear, Mask, Gloves, Ring, Backpack, ArmorArm, ArmorLeg, Jumpsuit,
    Syringe, Pills, Inhaler, RadAway, Meat, Produce, Packaged, Cooked, Water, Soda, Alcohol,
    Magazine, Note, Key, Keycard, BobbyPin, Bobblehead, Currency, Plan, Star, Device, Material,
};

enum class Form : std::uint8_t { Other, Weapon, Armor, Alchemy, Ammo, Book, Note, Misc, Key };

// TESObjectWEAP animation type.
enum class WeaponAnim : std::uint8_t {
    HandToHand, OneHandSword, OneHandDagger, OneHandAxe, OneHandMace, TwoHandSword, TwoHandAxe,
    Bow, Staff, Gun, Grenade, Mine,
};

struct ItemFacts {
    Form form{};
    std::string_view name;
    std::span<const std::string_view> keywords;  // keyword editor ids
    std::uint32_t formID{};
    WeaponAnim weaponAnim{WeaponAnim::Gun};
    std::uint32_t bipedSlots{};  // bit n is biped slot 30 + n
    bool powerArmor{}, armored{};
    bool looseMod{}, components{};

    bool Has(std::string_view keyword) const
    {
        return std::ranges::find(keywords, keyword) != keywords.end();
    }
};

// Item sorter tags ("[Tag] Name", FIS square-bracket style) win over the record classification.
inline constexpr std::pair<std::string_view, Glyph> kTags[]{
    {"10mm", Glyph::Pistol}, {"44P", Glyph::Pistol}, {"AcidSoaker", Glyph::Pistol}, {"Aid", Glyph::Medicine},
    {"AlienGun", Glyph::Energy}, {"Ammo", Glyph::Ammo}, {"AmmoCaliber", Glyph::Ammo}, {"AmmoCannon", Glyph::Missile},
    {"AmmoEnergy", Glyph::Cell}, {"AmmoMissile", Glyph::Missile}, {"AmmoShells", Glyph::Shells}, {"ArmL", Glyph::ArmorArm},
    {"ArmR", Glyph::ArmorArm}, {"Armor", Glyph::Armor}, {"AssaultRifle", Glyph::Rifle}, {"Axe", Glyph::Blade},
    {"Bandana", Glyph::Mask}, {"BaseballBat", Glyph::Blunt}, {"Baton", Glyph::Blunt}, {"Beer", Glyph::Alcohol},
    {"Board", Glyph::Blunt}, {"Bottle", Glyph::Drink}, {"Boxed", Glyph::Packaged}, {"BoxingGlove", Glyph::Fist},
    {"Cabot", Glyph::Drink}, {"Cake", Glyph::Cooked}, {"Canned", Glyph::Packaged}, {"Cannon", Glyph::Heavy},
    {"Cap", Glyph::Hat}, {"Chem", Glyph::Syringe}, {"Clothes", Glyph::Apparel}, {"Collectible", Glyph::Star},
    {"CombatKnife", Glyph::Blade}, {"CombatRifle", Glyph::Rifle}, {"Cryo", Glyph::Energy}, {"Currency", Glyph::Currency},
    {"Device", Glyph::Device}, {"DoubleShotgun", Glyph::Shotgun}, {"Dress", Glyph::Apparel}, {"Drink", Glyph::Drink},
    {"DrugInhalor", Glyph::Inhaler}, {"DrugPills", Glyph::Pills}, {"DrugPillsBlue", Glyph::Pills},
    {"DrugPillsOrange", Glyph::Pills}, {"DrugPillsPurple", Glyph::Pills}, {"DrugSyringe", Glyph::Syringe},
    {"DrugSyringeOrange", Glyph::Syringe}, {"DrugSyringePurple", Glyph::Syringe}, {"DrugSyringeRed", Glyph::Syringe},
    {"Energy", Glyph::Device}, {"Eyes", Glyph::Eyewear}, {"Fatman", Glyph::Launcher}, {"Flamethrower", Glyph::Heavy},
    {"FlareGun", Glyph::Pistol}, {"Food", Glyph::Food}, {"FoodStick", Glyph::Cooked}, {"FullArmor", Glyph::Armor},
    {"FullGasMask", Glyph::Mask}, {"FullHelm", Glyph::Helmet}, {"FullOutfit", Glyph::Apparel},
    {"FusionCore", Glyph::FusionCore}, {"Game", Glyph::Holotape}, {"Gamma", Glyph::Energy}, {"GasMask", Glyph::Mask},
    {"Gatling", Glyph::Heavy}, {"Gauntlet", Glyph::Fist}, {"GaussRifle", Glyph::Rifle}, {"Gloves", Glyph::Gloves},
    {"Grenade", Glyph::Grenade}, {"GrenadeCryo", Glyph::Grenade}, {"GrenadePlasma", Glyph::Grenade},
    {"GrenadePulse", Glyph::Grenade}, {"HandmadeRifle", Glyph::Rifle}, {"HarpoonGun", Glyph::Rifle}, {"Hat", Glyph::Hat},
    {"Helm", Glyph::Helmet}, {"Holotape", Glyph::Holotape}, {"HolotapeP", Glyph::Holotape},
    {"HolotapeT", Glyph::Holotape}, {"HolotapeV", Glyph::Holotape}, {"Holster", Glyph::Apparel},
    {"HuntingRifle", Glyph::Rifle}, {"InstitutePistol", Glyph::Energy}, {"InstituteRifle", Glyph::Energy},
    {"Jetpack", Glyph::Backpack}, {"JunkJet", Glyph::Heavy}, {"Key", Glyph::Key}, {"Knuckles", Glyph::Fist},
    {"LaserMusket", Glyph::Energy}, {"LaserPistol", Glyph::Energy}, {"LaserRifle", Glyph::Energy},
    {"LeadPipe", Glyph::Blunt}, {"Leaf", Glyph::Produce}, {"LegL", Glyph::ArmorLeg}, {"LegR", Glyph::ArmorLeg},
    {"Leveraction", Glyph::Rifle}, {"Liquor", Glyph::Alcohol}, {"Lockpick", Glyph::BobbyPin}, {"Machete", Glyph::Blade},
    {"Mask", Glyph::Mask}, {"Meat", Glyph::Meat}, {"MedInhalor", Glyph::Inhaler}, {"MedPackRed", Glyph::Medicine},
    {"MedPills", Glyph::Pills}, {"MedRobot", Glyph::Medicine}, {"MedSyringe", Glyph::Syringe},
    {"MedSyringeGreen", Glyph::Syringe}, {"MedSyringeOrange", Glyph::Syringe}, {"Melee", Glyph::Blunt},
    {"MeleeOneHand", Glyph::Blade}, {"MeleeTwoHand", Glyph::Blunt}, {"Military", Glyph::Apparel}, {"Mine", Glyph::Mine},
    {"MineBottlecap", Glyph::Mine}, {"MineCryo", Glyph::Mine}, {"MinePlasma", Glyph::Mine}, {"MinePulse", Glyph::Mine},
    {"Minigun", Glyph::Heavy}, {"Mod", Glyph::Mod}, {"Molotov", Glyph::Grenade}, {"Neck", Glyph::Ring},
    {"Note", Glyph::Note}, {"NoteMisc", Glyph::Note}, {"NotePubOcc", Glyph::Note}, {"Nuka", Glyph::Soda},
    {"NukaWorld", Glyph::Soda}, {"Other", Glyph::Junk}, {"PA_Raider", Glyph::PowerArmor}, {"Pack", Glyph::Backpack},
    {"PaddleBall", Glyph::Blunt}, {"Passcard", Glyph::Keycard}, {"Password", Glyph::Note},
    {"PerkBobblehead", Glyph::Bobblehead}, {"PerkMag", Glyph::Magazine}, {"Pipboy", Glyph::Device},
    {"PipeRevolver", Glyph::Pistol}, {"PipeRifle", Glyph::Rifle}, {"PipeWrench", Glyph::Blunt}, {"Pistol", Glyph::Pistol},
    {"PlasmaPistol", Glyph::Energy}, {"PlasmaRifle", Glyph::Energy}, {"PoleHook", Glyph::Blade},
    {"PoolCue", Glyph::Blunt}, {"PowerArmL", Glyph::PowerArmor}, {"PowerArmR", Glyph::PowerArmor},
    {"PowerArmor", Glyph::PowerArmor}, {"PowerFist", Glyph::Fist}, {"PowerHelm", Glyph::PowerArmor},
    {"PowerLegL", Glyph::PowerArmor}, {"PowerLegR", Glyph::PowerArmor}, {"PowerTorso", Glyph::PowerArmor},
    {"ProtectionSuit", Glyph::Jumpsuit}, {"Quest", Glyph::Note}, {"RadAway", Glyph::RadAway}, {"RadFood", Glyph::Food},
    {"RadX", Glyph::Pills}, {"Radio", Glyph::Device}, {"RadiumRifle", Glyph::Rifle}, {"Railway", Glyph::Rifle},
    {"Ranged", Glyph::Weapon}, {"Resource", Glyph::Material}, {"RevDword", Glyph::Blade}, {"Rifle", Glyph::Rifle},
    {"Ring", Glyph::Ring}, {"Ripper", Glyph::Blade}, {"Rocketlauncher", Glyph::Launcher}, {"RollingPin", Glyph::Blunt},
    {"SMB", Glyph::Weapon}, {"Scrap", Glyph::Junk}, {"SetCombat", Glyph::Armor}, {"SetCustom", Glyph::Armor},
    {"SetDCGuard", Glyph::Armor}, {"SetLeather", Glyph::Armor}, {"SetMarine", Glyph::Armor}, {"SetMetal", Glyph::Armor},
    {"SetRaider", Glyph::Armor}, {"SetRobot", Glyph::Armor}, {"SetSynth", Glyph::Armor}, {"Shish", Glyph::Blade},
    {"Shotgun", Glyph::Shotgun}, {"Shroom", Glyph::Produce}, {"SilverShroud", Glyph::Weapon}, {"Soup", Glyph::Cooked},
    {"StealthBoy", Glyph::Device}, {"Steak", Glyph::Meat}, {"Stew", Glyph::Cooked}, {"Stimpak", Glyph::Medicine},
    {"SuperSledge", Glyph::Blunt}, {"SwitchBlade", Glyph::Blade}, {"Sword", Glyph::Blade}, {"Syringer", Glyph::Rifle},
    {"SyringerDart", Glyph::Arrow}, {"T45", Glyph::PowerArmor}, {"T51", Glyph::PowerArmor}, {"T60", Glyph::PowerArmor},
    {"TheDeliverer", Glyph::Pistol}, {"ThirstZapper", Glyph::Pistol}, {"TireIron", Glyph::Blunt},
    {"Torso", Glyph::Armor}, {"Trap", Glyph::Mine}, {"Trash", Glyph::Junk}, {"Unarmed", Glyph::Fist},
    {"Underwear", Glyph::Apparel}, {"Unique", Glyph::Star}, {"Valuable", Glyph::Ring}, {"VaultSuit", Glyph::Jumpsuit},
    {"Vegetables", Glyph::Produce}, {"WalkingCane", Glyph::Blunt}, {"Water", Glyph::Water}, {"Water2", Glyph::Water},
    {"X01", Glyph::PowerArmor},
    // The rest of FIS's item-type keywords. Its faction, quest and radio tags name no item type, so the record decides.
    {"Camping", Glyph::Device}, {"Fedora", Glyph::Hat}, {"Melee1H", Glyph::Blade}, {"Missile", Glyph::Missile},
    {"NonHuman", Glyph::Armor}, {"OtherALCH", Glyph::Misc}, {"Settings", Glyph::Device}, {"SkillMag", Glyph::Magazine},
    {"SuperMutant", Glyph::Armor}, {"Unknown", Glyph::Armor},
};

inline std::string_view NameTag(std::string_view name)
{
    const auto start = name.find_first_not_of(' ');
    if (start == std::string_view::npos || name[start] != '[') return {};
    const auto end = name.find(']', start);
    return end == std::string_view::npos ? std::string_view{} : name.substr(start + 1, end - start - 1);
}

inline bool TagGlyph(std::string_view tag, Glyph& glyph)
{
    if (tag.empty()) return false;
    const auto found = std::ranges::find(kTags, tag, &std::pair<std::string_view, Glyph>::first);
    if (found == std::end(kTags)) return false;
    glyph = found->second;
    return true;
}

inline bool TaggedGlyph(std::string_view name, Glyph& glyph) { return TagGlyph(NameTag(name), glyph); }

inline constexpr std::uint32_t Slot(unsigned slot) { return 1u << (slot - 30); }

inline Glyph WeaponGlyph(const ItemFacts& item)
{
    switch (item.weaponAnim) {
    case WeaponAnim::HandToHand: return Glyph::Fist;
    case WeaponAnim::OneHandSword: case WeaponAnim::OneHandDagger: case WeaponAnim::OneHandAxe:
    case WeaponAnim::TwoHandSword: return Glyph::Blade;
    case WeaponAnim::OneHandMace: case WeaponAnim::TwoHandAxe: case WeaponAnim::Staff: return Glyph::Blunt;
    case WeaponAnim::Bow: return Glyph::Bow;
    case WeaponAnim::Grenade: return Glyph::Grenade;
    case WeaponAnim::Mine: return Glyph::Mine;
    case WeaponAnim::Gun: break;
    }
    if (item.Has("WeaponTypeMine")) return Glyph::Mine;
    if (item.Has("WeaponTypeGrenade") || item.Has("WeaponTypeThrown")) return Glyph::Grenade;
    if (item.Has("WeaponTypeBow") || item.Has("WeaponTypeCrossbow")) return Glyph::Bow;
    if (item.Has("WeaponTypeHeavyGun")) return item.Has("WeaponTypeExplosive") ? Glyph::Launcher : Glyph::Heavy;
    if (item.Has("WeaponTypeLaser") || item.Has("WeaponTypePlasma")) return Glyph::Energy;
    if (item.Has("WeaponTypeShotgun")) return Glyph::Shotgun;
    if (item.Has("WeaponTypePistol")) return Glyph::Pistol;
    if (item.Has("WeaponTypeRifle")) return Glyph::Rifle;
    return Glyph::Weapon;
}

inline Glyph ArmorGlyph(const ItemFacts& item)
{
    const auto slots = item.bipedSlots;
    if (item.powerArmor) return Glyph::PowerArmor;
    if (item.Has("B21_TES_ShieldEquipment")) return Glyph::Armor;  // Skyrim's and Oblivion's shields
    if (item.Has("VaultSuitKeyword")) return Glyph::Jumpsuit;
    // Underarmor: worn only in the [U] slots (36-40), under armor pieces.
    constexpr auto under = Slot(36) | Slot(37) | Slot(38) | Slot(39) | Slot(40);
    if ((slots & under) && !(slots & ~under)) return Glyph::Jumpsuit;
    if (item.Has("ArmorTypeHelmet")) return Glyph::Helmet;
    if (item.Has("ArmorTypeHat")) return Glyph::Hat;
    if (slots & Slot(33)) return Glyph::Apparel;
    if (slots & Slot(41)) return Glyph::Armor;
    if (slots & (Slot(30) | Slot(46))) return item.armored ? Glyph::Helmet : Glyph::Hat;
    if (slots & Slot(49)) return Glyph::Mask;
    if (slots & Slot(47)) return Glyph::Eyewear;
    if (slots & (Slot(42) | Slot(43))) return Glyph::ArmorArm;
    if (slots & (Slot(44) | Slot(45))) return Glyph::ArmorLeg;
    if (slots & (Slot(34) | Slot(35))) return Glyph::Gloves;
    if (slots & (Slot(50) | Slot(51))) return Glyph::Ring;
    return Glyph::Apparel;
}

// The Armor tab: armor pieces, helmets and power armor. Underarmor, outfits, hats and eyewear are Apparel, rated or not.
constexpr bool ArmorPiece(Glyph glyph)
{
    return glyph == Glyph::Armor || glyph == Glyph::ArmorArm || glyph == Glyph::ArmorLeg || glyph == Glyph::Helmet ||
           glyph == Glyph::PowerArmor;
}

inline Glyph AlchemyGlyph(const ItemFacts& item)
{
    if (item.Has("ObjectTypeStimpak")) return Glyph::Medicine;
    if (item.Has("ObjectTypeAlcohol")) return Glyph::Alcohol;
    if (item.Has("ObjectTypeNukaCola") || item.Has("ObjectTypeCaffeinated")) return Glyph::Soda;
    if (item.Has("ObjectTypeWater")) return Glyph::Water;
    if (item.Has("ObjectTypeDrink")) return Glyph::Drink;
    if (item.Has("FruitOrVegetable")) return Glyph::Produce;
    if (item.Has("ObjectTypeFood")) return Glyph::Food;
    if (item.Has("ObjectTypeChem")) return Glyph::Syringe;
    return Glyph::Medicine;
}

inline Glyph Classify(const ItemFacts& item)
{
    if (Glyph tagged; TaggedGlyph(item.name, tagged)) return tagged;
    // Fallout4.esm bobby pin and caps keep their hard-coded ids.
    if (item.formID == 0x0000000A) return Glyph::BobbyPin;
    if (item.formID == 0x0000000F) return Glyph::Currency;
    switch (item.form) {
    case Form::Weapon: return WeaponGlyph(item);
    case Form::Armor: return ArmorGlyph(item);
    case Form::Alchemy: return AlchemyGlyph(item);
    case Form::Ammo: return item.Has("isPowerArmorBattery") ? Glyph::FusionCore : Glyph::Ammo;
    case Form::Book: return item.Has("PerkMagKeyword") ? Glyph::Magazine : Glyph::Note;
    case Form::Note: return Glyph::Holotape;
    case Form::Key: return Glyph::Key;
    case Form::Misc:
        if (item.Has("BobbleheadKeyword")) return Glyph::Bobblehead;
        if (item.looseMod) return Glyph::Mod;
        return item.components ? Glyph::Junk : Glyph::Misc;
    case Form::Other: break;
    }
    return Glyph::Misc;
}
}
