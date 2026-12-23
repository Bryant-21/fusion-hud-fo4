#pragma once
#include "hud/NameplateRules.h"
#include "hud/Overlay.h"

#include <optional>
#include <string>
#include <vector>

namespace RE { class PlayerCharacter; class Actor; }

namespace fusionhud::nameplates {
struct Plate {
    overlay::WorldPoint head, base;
    fusionui::screens::hud::Nameplate look;
};

struct Target {
    std::uint32_t id{};
    Standing standing{};
    ImU32 color{};
    bool expanded{};
    std::string healthText;
    std::vector<fusionui::screens::hud::Resistance> resistances;
    int encounter{};  // hudrules::EncounterLevel
    std::string weapon;
};

overlay::WorldPoint HeadAnchor(RE::Actor& actor);
bool Pet(RE::Actor& actor, bool teammate);
void Sample(RE::PlayerCharacter* player, RE::Actor* target, Options options);
// Game thread, every frame.
void Track();
void Clear();
// Only After Damage is on. Any thread.
bool AfterDamage();
// A health hit on victim: may wake its bar for Only After Damage. Game thread.
void Struck(RE::Actor& victim, RE::Actor* attacker);
// Empty while nameplates are off or the sample is stale. Any thread.
std::vector<Plate> Plates();
// Any thread.
bool Any();
std::optional<Target> CurrentTarget();
// Game thread.
std::vector<std::string> Dots(RE::Actor& actor);
}
