#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace fusionhud::nameplates {
enum class Standing { Enemy, Ally, Neutral };

struct Options {
    bool enemies{}, allies{}, neutrals{}, expandedPanel{true};
    bool customTeamColor{};
    std::uint32_t teamColor{0x5EDBFF};
    bool targetWeapon{true};
    bool onlyAfterDamage{};
    bool uppercaseNames{};
    bool Enabled() const { return enemies || allies || neutrals; }
    bool Shows(Standing standing) const
    {
        return standing == Standing::Enemy ? enemies : standing == Standing::Ally ? allies : neutrals;
    }
    std::optional<std::uint32_t> ColorFor(Standing standing, bool inTeam) const
    {
        if (customTeamColor && inTeam && standing == Standing::Ally) return teamColor;
        return std::nullopt;
    }
};

struct PetRace {
    bool dogmeat{}, animal{}, creature{};
};
inline bool IsPet(bool teammate, PetRace race)
{
    return teammate && (race.dogmeat || race.animal || race.creature);
}

inline Standing Classify(bool hostile, bool ally)
{
    return hostile ? Standing::Enemy : ally ? Standing::Ally : Standing::Neutral;
}

// Only After Damage: a hit wakes the victim's bar when the player's side is in it, striking (the player, the team,
// settlers) or struck (an ally). Allies are hurt by enemies, so a striker-only rule would never wake theirs.
inline bool CountsHit(bool byPlayerSide, bool victimAllied)
{
    return byPlayerSide || victimAllied;
}

// A woken bar stays while its actor is hurt or fighting the player. Below .999: the two health reads can differ by
// float rounding at full health.
inline bool KeepsBar(float health, bool fightingPlayer)
{
    return health < .999F || fightingPlayer;
}

inline float AnchorHeight(float upperBound)
{
    return std::max(0.0F, upperBound);
}

inline float PlateScale(float distance)
{
    const auto nearby = .55F + .45F*std::clamp(distance/256.0F, 0.0F, 1.0F);
    return std::min(nearby, std::clamp(1.0F-distance/6000.0F, .55F, 1.0F));
}

inline std::optional<float> HealthFraction(float current, float maximum)
{
    if (!std::isfinite(current) || !std::isfinite(maximum) || maximum <= 0) return std::nullopt;
    return std::clamp(current / maximum, 0.0F, 1.0F);
}

// Creatures' claws and bites are unplayable weapons and bare hands have no name: neither shows.
inline std::string WeaponRow(bool playable, std::string_view name)
{
    return playable ? std::string{name} : std::string{};
}
}
