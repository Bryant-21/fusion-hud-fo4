#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fusionhud::itemsorter {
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

    // Only FIS's own tags (kTagIcons) count, so another mod's "[Word]" names stay as they are.
    inline std::string_view NameTag(std::string_view name) {
        const auto start = name.find_first_not_of(' ');
        if (start == std::string_view::npos || name[start] != '[') return {};
        const auto end = name.find(']', start);
        if (end == std::string_view::npos) return {};
        const auto tag = name.substr(start + 1, end - start - 1);
        return IconOf(tag).empty() ? std::string_view{} : tag;
    }

    // FIS's " | subtitle" parts stay; a name that would be left empty is kept.
    inline std::string Stripped(std::string_view name) {
        std::string out(name);
        if (const auto tag = NameTag(out); !tag.empty()) out.erase(0, out.find(']') + 1);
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

    // A tag no group of the family lists goes to the family's first group, as FIS files it.
    enum class Family : std::uint8_t { Weapons, Apparel, Aid, Misc, Junk, Mods, Ammo };
    struct TagGroup {
        Family family;
        std::string_view tags;
    };
    inline constexpr TagGroup kGroups[]{
        {Family::Weapons, "Grenade,GrenadeCryo,GrenadePlasma,GrenadePulse,Ammo,Molotov"},
        {Family::Weapons, "Mine,MineCryo,MinePlasma,MinePulse,MineBottlecap,Trap"},
        {Family::Weapons, "Melee,MeleeOneHand,MeleeTwoHand,Melee1H"},
        {Family::Weapons, "Unarmed,BoxingGlove,Knuckles,Gauntlet,PowerFist"},
        {Family::Weapons, "BaseballBat,Board,SuperSledge,TireIron,WalkingCane,PoolCue,RollingPin,LeadPipe,Baton,PipeWrench,PaddleBall"},
        {Family::Weapons, "CombatKnife,Shish,RevDword,SwitchBlade,Sword,Machete,Ripper,Axe,PoleHook"},
        {Family::Weapons, "Pistol,10mm,TheDeliverer,44P,InstitutePistol,PipeRevolver,LaserPistol,PlasmaPistol,AlienGun,FlareGun,Gamma,ThirstZapper,AcidSoaker"},
        {Family::Weapons, "Shotgun,DoubleShotgun"},
        {Family::Weapons, "Ranged,Cryo,Syringer,PipeRifle,Leveraction,Rifle,InstituteRifle,HuntingRifle,Railway,GaussRifle,LaserRifle,PlasmaRifle,SMB,CombatRifle,AssaultRifle,RadiumRifle,HarpoonGun,LaserMusket,HandmadeRifle"},
        {Family::Weapons, "Minigun,Gatling,Flamethrower,JunkJet,Cannon,Rocketlauncher,Fatman"},
        {Family::Weapons, "Unique"},
        {Family::Apparel, "Clothes,Hat,Cap,Fedora,Bandana,Eyes,Mask,GasMask,FullGasMask,Neck,Ring,Gloves,Underwear,FullOutfit,Dress,ProtectionSuit,Pack"},
        {Family::Apparel, "Armor,Helm,FullHelm,FullArmor,VaultSuit,Holster,ArmL,ArmR,LegL,LegR,Torso,SetRaider,SetLeather,SetMetal,SetMarine,SetCombat,SetSynth,SetDCGuard,SetCustom,SetRobot"},
        {Family::Apparel, "PowerArmor,PA_Raider,T45,T51,T60,X01,PowerHelm,PowerTorso,PowerArmL,PowerArmR,PowerLegL,PowerLegR,Jetpack"},
        {Family::Apparel, "NonHuman,Unknown"},
        {Family::Apparel, "SuperMutant"},
        {Family::Apparel, "Unique"},
        {Family::Aid, "Stimpak,Aid,MedSyringe,MedSyringeGreen,MedSyringeOrange,MedPills,MedRobot,MedPackRed,RadAway,RadX,MedInhalor"},
        {Family::Aid, "Chem,DrugSyringe,DrugSyringeRed,DrugSyringeOrange,DrugSyringePurple,DrugPills,DrugPillsBlue,DrugPillsPurple,DrugPillsOrange,DrugInhalor"},
        {Family::Aid, "Settings"},
        {Family::Aid, "Device"},
        {Family::Aid, "Food,RadFood,Stew,Soup,Meat,Steak,FoodStick,Vegetables,Leaf,Shroom,Cake,Canned,Boxed"},
        {Family::Aid, "Drink,Nuka"},
        {Family::Aid, "Liquor,Beer"},
        {Family::Misc, "Collectible,Valuable,Currency,Unique"},
        {Family::Misc, "PerkBobblehead"},
        {Family::Misc, "PerkMag,SkillMag"},
        {Family::Misc, "Ammo"},
        {Family::Misc, "Key,Password,Passcard"},
        {Family::Misc, "Trash"},
        {Family::Misc, "Other,Bottle"},
        {Family::Misc, "Note,NoteMisc,NotePubOcc"},
        {Family::Misc, "Holotape,HolotapeP,HolotapeT,HolotapeV"},
        {Family::Misc, "Game"},
        {Family::Misc, "Settings"},
        {Family::Misc, "Device"},
        {Family::Junk, "Resource"},
        {Family::Junk, "Scrap"},
        {Family::Junk, "Bottle"},
        {Family::Junk, "Currency"},
        {Family::Mods, "Mod"},
        {Family::Ammo, "FusionCore"},
        {Family::Ammo, "AmmoCaliber"},
        {Family::Ammo, "AmmoShells"},
        {Family::Ammo, "AmmoEnergy"},
        {Family::Ammo, "AmmoCannon"},
        {Family::Ammo, "AmmoMissile,Missile"},
        {Family::Ammo, "Ammo"},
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

    // Section::None (a row that is no record) takes the first group in any family that lists the tag.
    inline int Group(std::string_view tag, Section section) {
        if (tag.empty()) return kNoGroup;
        const bool any = section == Section::None;
        const auto family = FamilyOf(section);
        int first = 0;
        for (std::size_t i = 0; i < std::size(kGroups); ++i) {
            if (!any && kGroups[i].family != family) continue;
            if (!first) first = static_cast<int>(i) + 1;
            if (Lists(kGroups[i].tags, tag)) return static_cast<int>(i) + 1;
        }
        return any || !first ? kNoGroup : first;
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

    struct Options {
        bool enabled{true}, showTags{}, autoTag{true}, categorySort{true}, tagIcons{};
        template <class Document>
        static Options From(const Document& ini) {
            Options out;
            out.enabled = ini.GetBool("ItemSorter", "bEnabled", true);
            out.showTags = ini.GetBool("ItemSorter", "bShowTags", false);
            out.autoTag = ini.GetBool("ItemSorter", "bAutoTag", true);
            out.categorySort = ini.GetBool("ItemSorter", "bCategorySort", true);
            out.tagIcons = ini.GetBool("IconLibrary", "bEnabled", false);
            return out;
        }
    };

    struct Row {
        std::string name;
        std::string tag;
        int group{kNoGroup};
        std::string_view icon;
    };
    inline Row Read(const Options& options, std::string_view shown, Section section, const AutoRules* rules = nullptr,
                    std::string_view base = {}) {
        Row row{.name = std::string(shown)};
        if (!options.enabled) return row;
        std::string_view tag = NameTag(shown);
        if (!options.showTags) row.name = Stripped(shown);
        if (tag.empty() && options.autoTag && rules) tag = AutoTag(*rules, section, Stripped(shown), Stripped(base));
        row.tag = tag;
        if (options.categorySort) row.group = Group(tag, section);
        if (options.tagIcons) row.icon = IconOf(tag);
        return row;
    }
}
