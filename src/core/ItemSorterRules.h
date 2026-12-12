#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/TagConfigRules.h"
#include "transfer/core/IconClass.h"

namespace fusionhud::itemsorter {
    // Filled by lists/ItemSorter.cpp Load before any list reads it; empty without FIS.
    inline tagconfig::Config& Installed() {
        static tagconfig::Config config;
        return config;
    }

    // Keys go to Misc, as FIS's [MISC] rules expect.
    enum class Section : std::uint8_t { None, Weapon, Armor, Alchemy, Ammo, Book, Note, Misc, Junk, Mod };

    inline constexpr std::array<std::pair<std::string_view, Section>, 9> kSectionNames{{
        {"WEAP", Section::Weapon}, {"ARMO", Section::Armor}, {"ALCH", Section::Alchemy}, {"AMMO", Section::Ammo},
        {"BOOK", Section::Book}, {"NOTE", Section::Note}, {"MISC", Section::Misc}, {"JUNK", Section::Junk}, {"MODS", Section::Mod}}};

    inline Section SectionNamed(std::string_view name) {
        for (const auto& [text, section] : kSectionNames)
            if (text == name) return section;
        return Section::None;
    }

    inline std::string_view IconOf(std::string_view tag);
    inline std::string_view KnownTag(std::string_view tag);

    // Only FIS's own tags (kTagIcons) and those the installed tag configurations add count, so another mod's "[Word]"
    // names stay as they are. Other sorters' tag sets also write {Ammo}, (Food) and |Scrap|. Returns the name's own
    // spelling; KnownTag gives FIS's.
    inline std::string_view NameTag(std::string_view name) {
        const auto start = name.find_first_not_of(' ');
        if (start == std::string_view::npos) return {};
        constexpr std::string_view kOpen = "[{(|", kClose = "]})|";
        const auto bracket = kOpen.find(name[start]);
        if (bracket == std::string_view::npos) return {};
        const auto end = name.find(kClose[bracket], start + 1);
        if (end == std::string_view::npos) return {};
        const auto tag = name.substr(start + 1, end - start - 1);
        return KnownTag(tag).empty() ? std::string_view{} : tag;
    }

    // FIS's " | subtitle" parts stay; a name that would be left empty is kept.
    inline std::string Stripped(std::string_view name) {
        std::string out(name);
        if (const auto tag = NameTag(out); !tag.empty()) out.erase(0, name.find(tag) + tag.size() + 1);
        for (std::size_t open; (open = out.find("{{{")) != std::string::npos;) {
            const auto close = out.find("}}}", open + 3);
            if (close == std::string::npos) break;
            out.erase(open, close + 3 - open);
        }
        const auto first = out.find_first_not_of(' ');
        if (first == std::string::npos) return std::string(name);
        out.erase(0, first);
        out.erase(out.find_last_not_of(' ') + 1);
        return out;
    }

    // A tag no group of the family lists goes to the family's first group, as FIS files it. kGroups is FIS's container
    // tabs with its MCM's defaults, for when its category file is not installed.
    enum class Family : std::uint8_t { Weapons, Apparel, Aid, Misc, Junk, Mods, Ammo };
    struct TagGroup {
        Family family;
        std::string_view tags, id;  // id: FIS's tag group, which category addons add tags to
    };
    inline constexpr TagGroup kGroups[]{
        {Family::Weapons, "Grenade,GrenadeCryo,GrenadePlasma,GrenadePulse,Ammo,Molotov", "grenades"},
        {Family::Weapons, "Mine,MineCryo,MinePlasma,MinePulse,MineBottlecap,Trap", "mines"},
        {Family::Weapons, "Melee,MeleeOneHand,MeleeTwoHand,Melee1H", "melee_generic"},
        {Family::Weapons, "Unarmed,BoxingGlove,Knuckles,Gauntlet,PowerFist", "fist"},
        {Family::Weapons, "BaseballBat,Board,SuperSledge,TireIron,WalkingCane,PoolCue,RollingPin,LeadPipe,Baton,PipeWrench,PaddleBall", "blunt"},
        {Family::Weapons, "CombatKnife,Shish,RevDword,SwitchBlade,Sword,Machete,Ripper,Axe,PoleHook", "blade"},
        {Family::Weapons, "Pistol,10mm,TheDeliverer,44P,InstitutePistol,PipeRevolver,LaserPistol,PlasmaPistol,AlienGun,FlareGun,Gamma,ThirstZapper,AcidSoaker", "pistols"},
        {Family::Weapons, "Shotgun,DoubleShotgun", "shotguns"},
        {Family::Weapons, "Ranged,Cryo,Syringer,PipeRifle,Leveraction,Rifle,InstituteRifle,HuntingRifle,Railway,GaussRifle,LaserRifle,PlasmaRifle,SMB,CombatRifle,AssaultRifle,RadiumRifle,HarpoonGun,LaserMusket,HandmadeRifle", "rifles"},
        {Family::Weapons, "Minigun,Gatling,Flamethrower,JunkJet,Cannon,Rocketlauncher,Fatman", "heavies"},
        {Family::Weapons, "Unique", "uniques"},
        {Family::Apparel, "Clothes,Hat,Cap,Fedora,Bandana,Eyes,Mask,GasMask,FullGasMask,Neck,Ring,Gloves,Underwear,FullOutfit,Dress,ProtectionSuit,Pack", "clothes"},
        {Family::Apparel, "Armor,Helm,FullHelm,FullArmor,VaultSuit,Holster,ArmL,ArmR,LegL,LegR,Torso,SetRaider,SetLeather,SetMetal,SetMarine,SetCombat,SetSynth,SetDCGuard,SetCustom,SetRobot", "armors"},
        {Family::Apparel, "PowerArmor,PA_Raider,T45,T51,T60,X01,PowerHelm,PowerTorso,PowerArmL,PowerArmR,PowerLegL,PowerLegR,Jetpack", "powerarmors"},
        {Family::Apparel, "NonHuman,Non-Human,Unknown", "dogs"},
        {Family::Apparel, "SuperMutant", "supermutants"},
        {Family::Apparel, "Unique", "uniques"},
        {Family::Aid, "Stimpak,Aid,MedSyringe,MedSyringeGreen,MedSyringeOrange,MedPills,MedRobot,MedPackRed,RadAway,RadX,MedInhalor", "meds"},
        {Family::Aid, "Chem,DrugSyringe,DrugSyringeRed,DrugSyringeOrange,DrugSyringePurple,DrugPills,DrugPillsBlue,DrugPillsPurple,DrugPillsOrange,DrugInhalor", "drugs"},
        {Family::Aid, "Settings", "settings"},
        {Family::Aid, "Device", "devices"},
        {Family::Aid, "Food,RadFood,Stew,Soup,Meat,Steak,FoodStick,Vegetables,Leaf,Shroom,Cake,Canned,Boxed", "foods"},
        {Family::Aid, "Drink,Nuka", "drinks"},
        {Family::Aid, "Liquor,Beer", "alcs"},
        {Family::Misc, "Collectible,Valuable,Currency,Unique", "valuables"},
        {Family::Misc, "PerkBobblehead,Perk: Bobblehead", "bobbleheads"},
        {Family::Misc, "PerkMag,SkillMag,Perk: Mag,Skill: Mag", "mags"},
        {Family::Misc, "Ammo", "ammo"},
        {Family::Misc, "Key,Password,Passcard", "keys"},
        {Family::Misc, "Trash", "trash"},
        {Family::Misc, "Other,Bottle", "misc_other"},
        {Family::Misc, "Note,NoteMisc,NotePubOcc", "notes"},
        {Family::Misc, "Holotape,HolotapeP,HolotapeT,HolotapeV", "holos"},
        {Family::Misc, "Game", "games"},
        {Family::Misc, "Settings", "settings"},
        {Family::Misc, "Device", "devices"},
        {Family::Junk, "Resource", "resources"},
        {Family::Junk, "Scrap", "junk_scraps"},
        {Family::Junk, "Bottle", "junk_bottles"},
        {Family::Junk, "Currency", "junk_currency"},
        {Family::Mods, "Mod", "mods"},
        {Family::Ammo, "FusionCore", "fusioncores"},
        {Family::Ammo, "AmmoCaliber", "ammo_caliber"},
        {Family::Ammo, "AmmoShells", "ammo_shells"},
        {Family::Ammo, "AmmoEnergy", "ammo_energy"},
        {Family::Ammo, "AmmoCannon", "ammo_cannon"},
        {Family::Ammo, "AmmoMissile,Missile", "ammo_missiles"},
        {Family::Ammo, "Ammo", "ammo_other"},
    };

    inline constexpr int kNoGroup = 1000;

    inline Family FamilyOf(Section section) {
        switch (section) {
            case Section::Weapon: return Family::Weapons;
            case Section::Armor: return Family::Apparel;
            case Section::Alchemy: return Family::Aid;
            case Section::Junk: return Family::Junk;
            case Section::Mod: return Family::Mods;
            case Section::Ammo: return Family::Ammo;
            default: return Family::Misc;
        }
    }

    inline bool Lists(std::string_view tags, std::string_view tag) {
        for (std::size_t start = 0; start <= tags.size();) {
            const auto end = std::min(tags.find(',', start), tags.size());
            if (tags.substr(start, end - start) == tag) return true;
            start = end + 1;
        }
        return false;
    }

    inline Family FamilyOf(std::string_view src) {
        if (src == "WEAPONS") return Family::Weapons;
        if (src == "APPAREL") return Family::Apparel;
        if (src == "AID") return Family::Aid;
        if (src == "JUNK") return Family::Junk;
        if (src == "MODS") return Family::Mods;
        if (src == "AMMO") return Family::Ammo;
        return Family::Misc;
    }

    // Section::None (a row that is no record) takes the first group in any family that lists the tag.
    inline int Group(std::string_view tag, Section section) {
        if (tag.empty()) return kNoGroup;
        const bool any = section == Section::None;
        const auto family = FamilyOf(section);
        const auto& installed = Installed();
        int first = 0;
        if (const auto& sorted = installed.sorted; !sorted.empty()) {
            for (std::size_t i = 0; i < sorted.size(); ++i) {
                if (!any && FamilyOf(sorted[i].src) != family) continue;
                if (!first) first = static_cast<int>(i) + 1;
                if (std::ranges::binary_search(sorted[i].tags, tag)) return static_cast<int>(i) + 1;
            }
            return any || !first ? kNoGroup : first;
        }
        for (std::size_t i = 0; i < std::size(kGroups); ++i) {
            if (!any && kGroups[i].family != family) continue;
            if (!first) first = static_cast<int>(i) + 1;
            if (Lists(kGroups[i].tags, tag)) return static_cast<int>(i) + 1;
        }
        auto addedTo = [&](std::string_view id) {
            if (const auto added = installed.groups.find(tag); added != installed.groups.end() && std::ranges::find(added->second, id) != added->second.end())
                return true;
            const auto group = std::ranges::find(installed.tagGroups, id, &tagconfig::TagGroup::id);
            return group != installed.tagGroups.end() && std::ranges::find(group->tags, tag) != group->tags.end();
        };
        for (std::size_t i = 0; i < std::size(kGroups); ++i)
            if ((any || kGroups[i].family == family) && addedTo(kGroups[i].id)) return static_cast<int>(i) + 1;
        return any || !first ? kNoGroup : first;
    }

    inline std::string_view GroupId(int group) {
        if (group < 1 || group >= kNoGroup) return {};
        const auto at = static_cast<std::size_t>(group - 1);
        if (const auto& sorted = Installed().sorted; !sorted.empty()) return at < sorted.size() ? std::string_view(sorted[at].id) : std::string_view{};
        return at < std::size(kGroups) ? kGroups[at].id : std::string_view{};
    }

    inline constexpr std::pair<std::string_view, std::string_view> kTagIcons[]{
        {"10mm", "pistol"}, {"44P", "pistol"}, {"Acadia", "quest"}, {"AcidSoaker", "pistol"}, {"Aid", "syringe"},
        {"AlienGun", "pistol"}, {"Ammo", "ammo"}, {"AmmoCaliber", "ammo"}, {"AmmoCannon", "ammo"}, {"AmmoEnergy", "battery"},
        {"AmmoMissile", "rocket"}, {"AmmoShells", "ammo"}, {"Anarchy", "skull"}, {"ArmL", "arm_left"}, {"ArmR", "arm_right"},
        {"Armor", "torso"}, {"AssaultRifle", "rifle"}, {"Atom", "radiation"}, {"Atom2", "radiation"}, {"Axe", "sword"},
        {"Bandana", "gasmask"}, {"BaseballBat", "sledge"}, {"Baton", "sledge"}, {"Beer", "glass"}, {"Biohazard", "radiation"},
        {"Board", "sledge"}, {"Bottle", "bottle"}, {"Boxed", "food"}, {"BoxingGlove", "fist"}, {"Brotherhood", "quest"},
        {"Cabot", "quest"}, {"Cake", "food"}, {"Camping", "tent"}, {"Canned", "can"}, {"Cannon", "rocket"}, {"Cap", "hat"},
        {"Chem", "syringe"}, {"Clothes", "shirt"}, {"Collectible", "star"}, {"CombatKnife", "sword"}, {"CombatRifle", "rifle"},
        {"Companion", "quest"}, {"Cryo", "snow"}, {"Currency", "cap"}, {"Defense2", "shield"}, {"Device", "bolt"},
        {"DiamondCity", "quest"}, {"Distress", "quest"}, {"DoubleShotgun", "rifle"}, {"Dress", "shirt"}, {"Drink", "bottle"},
        {"DrugInhalor", "pill"}, {"DrugPills", "pill"}, {"DrugPillsBlue", "pill"}, {"DrugPillsOrange", "pill"},
        {"DrugPillsPurple", "pill"}, {"DrugSyringe", "syringe"}, {"DrugSyringeOrange", "syringe"},
        {"DrugSyringePurple", "syringe"}, {"DrugSyringeRed", "syringe"}, {"Energy", "bolt"}, {"Eyes", "goggles"},
        {"FarHarbor", "quest"}, {"Fatman", "rocket"}, {"Fedora", "hat"}, {"Fire", "flame"}, {"Flamethrower", "flame"},
        {"FlareGun", "pistol"}, {"Food", "food"}, {"FoodStick", "meat"}, {"FullArmor", "torso"}, {"FullGasMask", "gasmask"},
        {"FullHelm", "helmet"}, {"FullOutfit", "shirt"}, {"FusionCore", "battery"}, {"Game", "terminal"}, {"Gamma", "pistol"},
        {"GasMask", "gasmask"}, {"Gatling", "rocket"}, {"Gauntlet", "fist"}, {"GaussRifle", "rifle"}, {"Gloves", "glove"},
        {"Goodneighbor", "quest"}, {"Grenade", "grenade"}, {"GrenadeCryo", "grenade"}, {"GrenadePlasma", "grenade"},
        {"GrenadePulse", "grenade"}, {"HandmadeRifle", "rifle"}, {"Harbor", "quest"}, {"HarpoonGun", "rifle"}, {"Hat", "hat"},
        {"Helm", "helmet"}, {"Holotape", "note"}, {"HolotapeP", "note"}, {"HolotapeT", "note"}, {"HolotapeV", "note"},
        {"Holster", "torso"}, {"HuntingRifle", "rifle"}, {"Institute", "quest"}, {"InstitutePistol", "pistol"},
        {"InstituteRifle", "rifle"}, {"Jetpack", "backpack"}, {"JunkJet", "rocket"}, {"Key", "key"}, {"Knuckles", "fist"},
        {"LaserMusket", "rifle"}, {"LaserPistol", "pistol"}, {"LaserRifle", "rifle"}, {"LeadPipe", "sledge"}, {"Leaf", "leaf"},
        {"LegL", "leg_left"}, {"LegR", "leg_right"}, {"Leveraction", "rifle"}, {"Liquor", "glass"}, {"Lockpick", "bobbypin"},
        {"Machete", "sword"}, {"MainQuest", "quest"}, {"Mask", "gasmask"}, {"Meat", "meat"}, {"MedInhalor", "pill"},
        {"MedPackRed", "bottle"}, {"MedPills", "pill"}, {"MedRobot", "wrench"}, {"MedSyringe", "syringe"},
        {"MedSyringeGreen", "syringe"}, {"MedSyringeOrange", "syringe"}, {"Melee", "sledge"}, {"Melee1H", "sword"},
        {"MeleeOneHand", "sword"}, {"MeleeTwoHand", "sledge"}, {"Military", "quest"}, {"Mine", "mine"},
        {"MineBottlecap", "mine"}, {"MineCryo", "mine"}, {"MinePlasma", "mine"}, {"MinePulse", "mine"}, {"Minigun", "rocket"},
        {"Minutemen", "quest"}, {"Missile", "rocket"}, {"Mod", "wrench"}, {"Molotov", "grenade"}, {"Neck", "ring"},
        {"NonHuman", "torso"}, {"Note", "book"}, {"NoteMisc", "book"}, {"NotePubOcc", "book"}, {"Nuka", "bottle"},
        {"NukaWorld", "quest"}, {"Other", "crate"}, {"OtherALCH", "crate"}, {"PA_Raider", "pa"}, {"Pack", "backpack"},
        {"Non-Human", "torso"}, {"Perk: Bobblehead", "bobblehead"}, {"Perk: Mag", "book"}, {"Skill: Mag", "book"},
        {"PaddleBall", "sledge"}, {"Passcard", "keycard"}, {"Password", "book"}, {"PerkBobblehead", "bobblehead"},
        {"PerkMag", "book"}, {"Pipboy", "terminal"}, {"PipeRevolver", "pistol"}, {"PipeRifle", "rifle"},
        {"PipeWrench", "sledge"}, {"Pistol", "pistol"}, {"PlasmaPistol", "pistol"}, {"PlasmaRifle", "rifle"},
        {"PoleHook", "sword"}, {"PoolCue", "sledge"}, {"PowerArmL", "pa"}, {"PowerArmR", "pa"}, {"PowerArmor", "pa"},
        {"PowerFist", "fist"}, {"PowerHelm", "pa"}, {"PowerLegL", "pa"}, {"PowerLegR", "pa"}, {"PowerTorso", "pa"},
        {"ProtectionSuit", "vaultsuit"}, {"Quest", "quest"}, {"RadAway", "bottle"}, {"RadFood", "food"}, {"RadX", "pill"},
        {"Radio", "quest"}, {"RadiumRifle", "rifle"}, {"Raid", "skull"}, {"Railroad", "quest"}, {"Railway", "rifle"},
        {"Ranged", "rifle"}, {"Resource", "ingot"}, {"RevDword", "sword"}, {"Rifle", "rifle"}, {"Ring", "ring"},
        {"Ripper", "sword"}, {"Robot", "quest"}, {"Rocketlauncher", "rocket"}, {"RollingPin", "sledge"}, {"SMB", "rifle"},
        {"Scrap", "gear"}, {"SetCombat", "torso"}, {"SetCustom", "torso"}, {"SetDCGuard", "torso"}, {"SetLeather", "torso"},
        {"SetMarine", "torso"}, {"SetMetal", "torso"}, {"SetRaider", "torso"}, {"SetRobot", "torso"}, {"SetSynth", "torso"},
        {"Settings", "gear"}, {"Shish", "sword"}, {"Shotgun", "rifle"}, {"Shroom", "leaf"}, {"SilverShroud", "quest"},
        {"SkillMag", "book"}, {"SkullCowboy", "skull"}, {"Skylane", "quest"}, {"Soup", "food"}, {"StarOutline", "star"},
        {"StealthBoy", "bolt"}, {"Steak", "meat"}, {"Stew", "food"}, {"Stimpak", "syringe"}, {"SuperMutant", "torso"},
        {"SuperSledge", "sledge"}, {"SwitchBlade", "sword"}, {"Sword", "sword"}, {"Syringer", "rifle"},
        {"SyringerDart", "dart"}, {"T45", "pa"}, {"T51", "pa"}, {"T60", "pa"}, {"TheDeliverer", "pistol"},
        {"ThirstZapper", "pistol"}, {"TireIron", "sledge"}, {"Torso", "torso"}, {"Trap", "mine"}, {"Trash", "trash"},
        {"Unarmed", "fist"}, {"Underwear", "shirt"}, {"Unique", "star"}, {"Unknown", "torso"}, {"Valuable", "gem"},
        {"VaultSuit", "vaultsuit"}, {"VaultTec", "quest"}, {"Vegetables", "leaf"}, {"WalkingCane", "sledge"},
        {"Warning", "quest"}, {"Water", "water"}, {"Water2", "water"}, {"X01", "pa"},
    };

    inline std::string_view IconOf(std::string_view tag) {
        const auto found = std::ranges::find(kTagIcons, tag, &std::pair<std::string_view, std::string_view>::first);
        return found == std::end(kTagIcons) ? std::string_view{} : found->second;
    }

    // FO4's HUD rollover shows names in capitals, "[CURRENCY]" for [Currency]; an exact spelling wins. Tags are ASCII,
    // so only ASCII letters fold.
    inline std::string_view KnownTag(std::string_view tag) {
        if (tag.empty()) return {};
        const auto& installed = Installed();
        if (const auto found = std::ranges::find(kTagIcons, tag, &std::pair<std::string_view, std::string_view>::first); found != std::end(kTagIcons))
            return found->first;
        if (const auto found = installed.tags.find(tag); found != installed.tags.end()) return found->first;
        if (const auto found = installed.listed.find(tag); found != installed.listed.end()) return *found;
        const auto fold = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
        const auto same = [&](std::string_view known) { return std::ranges::equal(known, tag, {}, fold, fold); };
        for (const auto& [known, icon] : kTagIcons)
            if (same(known)) return known;
        for (const auto& [known, entry] : installed.tags)
            if (same(known)) return known;
        for (const auto& known : installed.listed)
            if (same(known)) return known;
        return {};
    }

    inline std::string_view ClassArt(int glyph) {
        using G = transfer::iconclass::Glyph;
        if (glyph < 0) return "crate";
        switch (static_cast<G>(glyph)) {
            case G::Weapon: case G::Rifle: case G::Shotgun: case G::Bow: return "rifle";
            case G::Pistol: case G::Energy: return "pistol";
            case G::Heavy: case G::Launcher: case G::Missile: return "rocket";
            case G::Blade: return "sword";
            case G::Blunt: return "sledge";
            case G::Fist: return "fist";
            case G::Grenade: return "grenade";
            case G::Mine: return "mine";
            case G::Apparel: return "shirt";
            case G::Armor: return "torso";
            case G::PowerArmor: return "pa";
            case G::Hat: return "hat";
            case G::Helmet: return "helmet";
            case G::Eyewear: return "goggles";
            case G::Mask: return "gasmask";
            case G::Gloves: return "glove";
            case G::Ring: return "ring";
            case G::Backpack: return "backpack";
            case G::ArmorArm: return "arm_left";
            case G::ArmorLeg: return "leg_left";
            case G::Jumpsuit: return "vaultsuit";
            case G::Medicine: case G::Syringe: return "syringe";
            case G::Pills: case G::Inhaler: return "pill";
            case G::RadAway: case G::Drink: case G::Soda: return "bottle";
            case G::Food: case G::Packaged: case G::Cooked: return "food";
            case G::Meat: return "meat";
            case G::Produce: return "leaf";
            case G::Water: return "water";
            case G::Alcohol: return "glass";
            case G::Ammo: case G::Shells: return "ammo";
            case G::Cell: case G::FusionCore: return "battery";
            case G::Arrow: return "dart";
            case G::Junk: return "gear";
            case G::Material: return "ingot";
            case G::Mod: return "wrench";
            case G::Book: case G::Magazine: return "book";
            case G::Holotape: case G::Note: case G::Plan: return "note";
            case G::Key: return "key";
            case G::Keycard: return "keycard";
            case G::BobbyPin: return "bobbypin";
            case G::Bobblehead: return "bobblehead";
            case G::Currency: return "cap";
            case G::Star: return "star";
            case G::Device: return "bolt";
            default: return "crate";
        }
    }

    struct AutoRules {
        struct Rule {
            std::string match, tag;
        };
        std::unordered_map<std::string, std::string> index[10];
        std::vector<Rule> rules[10];
        std::string fallback[10];
    };

    inline std::vector<std::string_view> Lines(std::string_view text) {
        std::vector<std::string_view> lines;
        for (std::size_t start = 0; start < text.size();) {
            auto end = text.find('\n', start);
            if (end == std::string_view::npos) end = text.size();
            auto line = text.substr(start, end - start);
            if (line.ends_with('\r')) line.remove_suffix(1);
            lines.push_back(line);
            start = end + 1;
        }
        return lines;
    }

    // Matching is case-sensitive substring, as FIS lists "Glasses" and "glasses" apart. [FIXES] is for FallUI's HUD
    // rollovers that have no item type; lists always know theirs, so it is skipped.
    inline void ParseAutoTags(std::string_view text, AutoRules& out) {
        auto section = Section::None;
        for (auto line : Lines(text)) {
            if (line.empty() || line.front() == ';') continue;
            if (line.front() == '[' && line.back() == ']') {
                section = SectionNamed(line.substr(1, line.size() - 2));
                continue;
            }
            const auto equals = line.find('=');
            if (section == Section::None || equals == std::string_view::npos || equals == 0) continue;
            const auto tag = NameTag(line.substr(equals + 1));
            if (tag.empty()) continue;
            const auto match = line.substr(0, equals);
            const auto at = static_cast<std::size_t>(section);
            if (match == "*") {
                if (out.fallback[at].empty()) out.fallback[at] = tag;
            } else out.rules[at].push_back({std::string(match), std::string(tag)});
        }
    }

    // Every field is separated by U+001F; the first tag a name gets wins.
    inline void ParseIndex(std::string_view text, AutoRules& out) {
        auto section = Section::None;
        for (auto line : Lines(text)) {
            if (line.empty()) continue;
            if (line.front() != '[') {
                section = SectionNamed(line);
                continue;
            }
            const auto tag = NameTag(line);
            if (section == Section::None || tag.empty()) continue;
            auto& names = out.index[static_cast<std::size_t>(section)];
            for (auto field = line.find('\x1F'); field != std::string_view::npos;) {
                const auto next = line.find('\x1F', field + 1);
                const auto name = line.substr(field + 1, (next == std::string_view::npos ? line.size() : next) - field - 1);
                if (!name.empty()) names.try_emplace(std::string(name), std::string(tag));
                field = next;
            }
        }
    }

    inline std::string_view AutoTag(const AutoRules& rules, Section section, std::string_view shown, std::string_view base = {}) {
        if (section == Section::None) return {};
        const auto at = static_cast<std::size_t>(section);
        for (const auto name : {shown, base}) {
            if (name.empty()) continue;
            if (const auto hit = rules.index[at].find(std::string(name)); hit != rules.index[at].end()) return hit->second;
        }
        for (const auto& rule : rules.rules[at])
            if (shown.find(rule.match) != std::string_view::npos) return rule.tag;
        return rules.fallback[at];
    }

    // FIS ships en, de, es, esmx, fr, it, pl, ptbr and ru; anything else reads the English files.
    inline std::string_view LanguageCode(std::string_view language) {
        constexpr std::array<std::string_view, 9> shipped{"en", "de", "es", "esmx", "fr", "it", "pl", "ptbr", "ru"};
        std::string lower(language);
        for (auto& c : lower)
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        const auto found = std::ranges::find(shipped, lower);
        return found == shipped.end() ? "en" : *found;
    }

    enum class IconStyle : std::uint8_t { Dynamic, Fusion, FallUI, None };
    inline IconStyle IconStyleOf(std::string_view value) {
        return value == "fusion" || value == "static" ? IconStyle::Fusion : value == "fallui" ? IconStyle::FallUI : value == "none" ? IconStyle::None : IconStyle::Dynamic;
    }

    struct Options {
        bool enabled{true}, showTags{}, autoTag{true}, categorySort{true};
        IconStyle icons{IconStyle::Dynamic};
        std::string iconLibrary{"auto"};
        template <class Document>
        static Options From(const Document& ini) {
            Options out;
            out.enabled = ini.GetBool("ItemSorter", "bEnabled", true);
            out.showTags = ini.GetBool("ItemSorter", "bShowTags", false);
            out.autoTag = ini.GetBool("ItemSorter", "bAutoTag", true);
            out.categorySort = ini.GetBool("ItemSorter", "bCategorySort", true);
            out.icons = IconStyleOf(ini.GetString("Icons", "sStyle", std::string("dynamic")));
            out.iconLibrary = ini.GetString("Icons", "sFallUILibrary", std::string("auto"));
            return out;
        }
    };

    struct Row {
        std::string name;
        std::string tag;
        int group{kNoGroup};
        int folder{kNoGroup};  // the tag's group even when lists do not sort by it: the Pip-Boy folder
        std::string_view icon;
    };
    inline Row Read(const Options& options, std::string_view shown, Section section, const AutoRules* rules = nullptr,
                    std::string_view base = {}) {
        Row row{.name = std::string(shown)};
        if (!options.enabled) return row;
        std::string_view tag = KnownTag(NameTag(shown));
        if (!options.showTags) row.name = Stripped(shown);
        if (tag.empty() && options.autoTag && rules) tag = AutoTag(*rules, section, Stripped(shown), Stripped(base));
        row.tag = tag;
        row.folder = Group(tag, section);
        if (options.categorySort) row.group = row.folder;
        if (options.icons == IconStyle::Fusion || options.icons == IconStyle::FallUI) row.icon = IconOf(tag);
        return row;
    }
}
