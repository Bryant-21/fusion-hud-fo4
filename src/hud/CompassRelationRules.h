#pragma once
#include <chrono>
#include <cstdint>

namespace fusionhud::compass {
enum class Relation { kNone, kAlly, kNeutral, kTeam, kCorpse };

// Varies per actor and read, so a crowd first seen on one frame is not read again on one frame.
inline std::chrono::milliseconds FactsLife(std::uint32_t handle, std::uint64_t when)
{
    const auto seed = handle ^ static_cast<std::uint32_t>(when);
    return std::chrono::milliseconds{400 + (seed * 2654435761u >> 16) % 201};
}

struct Options {
    bool allies{true}, neutrals{true}, team{}, notableOnly{};
};

// FIGHT_REACTION values: neutral 0, enemy 1, ally 2, friend 3.
struct Candidate {
    bool dead{};
    bool hostile{};
    bool teammate{};
    bool notable{};
    int reaction{};
    float distanceSq{};
};

// Hostile actors are left to the engine, which marks them only once they are in combat with the player.
inline Relation Classify(const Candidate& actor, float rangeSq, Options options = {})
{
    if (actor.dead || actor.hostile || actor.distanceSq >= rangeSq) return Relation::kNone;
    if (actor.teammate && options.team) return Relation::kTeam;
    if (actor.teammate || actor.reaction == 2 || actor.reaction == 3)
        return options.allies ? Relation::kAlly : Relation::kNone;
    if (actor.reaction == 1 || !options.neutrals || (options.notableOnly && !actor.notable)) return Relation::kNone;
    return Relation::kNeutral;
}

inline const char* Look(Relation relation)
{
    switch (relation) {
    case Relation::kAlly: return "B21:Ally";
    case Relation::kNeutral: return "B21:Neutral";
    case Relation::kTeam: return "B21:Team";
    case Relation::kCorpse: return "B21:Corpse";
    default: return "B21:Hostile";
    }
}
}
