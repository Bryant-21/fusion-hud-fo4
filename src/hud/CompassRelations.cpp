#include "pch.h"
#include "hud/CompassRelations.h"
#include "GameIDs.h"
#include "hud/Nameplates.h"
#include "hud/Pull.h"
#include "hud/StatusHud.h"
#include "lists/Corpses.h"

#include <MinHook.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fusionhud::compass {
namespace {
using UpdateEnemies = void (*)(void*);
using CalculateAngle = void (*)(void*, const RE::ObjectRefHandle&, RE::MarkerIconTypes, bool, bool);
UpdateEnemies originalUpdate{};
std::atomic<Options> currentOptions{Options{}};
std::mutex lock;
// Flat lists: the marker job rebuilds them every frame, and a vector keeps its storage.
using Marked = std::vector<std::pair<std::uint32_t, Relation>>;
Marked relations;
std::vector<std::uint32_t> pets;          // the marked teammates that are pets, read under `lock`
std::vector<std::uint32_t> providerTeam;  // SampleTeam's, read under `lock`
// What the engine's relation calls said about an actor, kept briefly: the marker job runs every frame and each call walks factions.
struct Facts { bool hostile, notable, petKind; int reaction; std::chrono::steady_clock::time_point until; };
std::unordered_map<std::uint32_t, Facts> facts;  // the marker job only

auto Find(const Marked& marked, std::uint32_t handle)
{
    return std::ranges::find(marked, handle, &Marked::value_type::first);
}

std::uint32_t Bits(const RE::ObjectRefHandle& handle)
{
    std::uint32_t value;
    std::memcpy(&value, &handle, sizeof(value));
    return value;
}

int FightReaction(RE::Actor& actor, RE::Actor& player)
{
    using func_t = std::int32_t (*)(RE::Actor*, RE::Actor*);
    static REL::Relocation<func_t> func{ids::Compass::FactionFightReaction};
    return func(&actor, &player);
}

bool PlayerTeammate(const RE::Actor& actor)
{
    // IsPlayerTeammate reads this bit on OG and AE (as TeamRoster.cpp does).
    return (actor.niFlags.flags & (1U << 26)) != 0;
}

// Named (TESNPC's Unique flag), essential (the actor's own flag, which quest aliases set, or the base's) or a merchant
// (a vendor faction cached on the actor, or one of the base's factions flagged Vendor, FACT DATA 0x4000).
bool Notable(RE::Actor& actor)
{
    if (actor.boolFlags.all(RE::Actor::BOOL_FLAGS::kEssential) || actor.vendorFaction) return true;
    const auto* npc = actor.GetNPC();
    if (!npc) return false;
    if (npc->IsUnique() || npc->IsEssential()) return true;
    for (const auto& rank : npc->factions)
        if (rank.faction && rank.rank >= 0 && (rank.faction->data.flags & 0x4000)) return true;
    return false;
}

// Runs on the HUD marker job after the engine has queued its enemy markers; the functor caps the total
// at 48, so allies, neutrals and corpses only take slots the enemies left.
void UpdateEnemyMarkers(void* functor)
{
    originalUpdate(functor);
    const auto options = currentOptions.load();
    static Marked next;  // the marker job only
    static std::vector<std::uint32_t> nextPets;  // the marker job only
    next.clear();
    nextPets.clear();
    auto* player = RE::PlayerCharacter::GetSingleton();
    auto* processes = RE::ProcessLists::GetSingleton();
    static REL::Relocation<CalculateAngle> calculate{ids::Compass::CalculateCompassAngle};
    if (player && processes && statushud::IsReady() && (options.allies || options.neutrals)) {
        using range_t = float (*)();
        static REL::Relocation<range_t> range{ids::Compass::HostileEnemyMaxDistance};
        const auto distance = range();
        const auto origin = player->GetPosition();
        const auto now = std::chrono::steady_clock::now();
        std::erase_if(facts, [&](const auto& kept) { return kept.second.until <= now; });
        static std::vector<std::uint32_t> team;  // the marker job only
        {
            std::scoped_lock guard{lock};
            team = providerTeam;
        }
        for (const auto& handle : processes->highActorHandles) {
            const auto pointer = handle.get();
            auto* actor = pointer.get();
            if (!actor || actor == player || !actor->Get3D()) continue;
            Candidate candidate;
            candidate.dead = actor->IsDead(false);
            candidate.distanceSq = actor->GetPosition().GetSquaredDistance(origin);
            if (candidate.dead || candidate.distanceSq >= distance * distance) continue;
            const auto target = actor->GetHandle();
            const auto bits = Bits(target);
            auto known = facts.find(bits);
            if (known == facts.end())
                known = facts.emplace(bits, Facts{actor->GetHostileToActor(player) != 0, Notable(*actor), nameplates::Pet(*actor, true),
                                                  FightReaction(*actor, *player), now + FactsLife(bits, now.time_since_epoch().count())}).first;
            candidate.hostile = known->second.hostile;
            candidate.teammate = PlayerTeammate(*actor) || std::ranges::find(team, bits) != team.end();
            candidate.notable = options.notableOnly && known->second.notable;
            candidate.reaction = known->second.reaction;
            const auto relation = Classify(candidate, distance * distance, options);
            if (relation == Relation::kNone) continue;
            next.emplace_back(bits, relation);
            if (candidate.teammate && known->second.petKind) nextPets.push_back(bits);
            calculate(functor, target, RE::MarkerIconTypes::kEnemy, false, false);
        }
    }
    if (player && statushud::IsReady())
        for (const auto bits : corpses::Markers()) {
            RE::ObjectRefHandle target;
            std::memcpy(&target, &bits, sizeof(bits));
            if (!target.get() || Find(next, bits) != next.end()) continue;
            next.emplace_back(bits, Relation::kCorpse);
            calculate(functor, target, RE::MarkerIconTypes::kEnemy, false, false);
        }
    std::scoped_lock guard{lock};
    relations.swap(next);
    pets.swap(nextPets);
}
}

void Configure(Options options)
{
    currentOptions = options;
}

void SampleTeam()
{
    std::vector<std::uint32_t> next;
    auto* processes = RE::ProcessLists::GetSingleton();
    if (processes && currentOptions.load().team && pull::AnyProvider())
        for (const auto& handle : processes->highActorHandles) {
            const auto actor = handle.get();
            if (actor && pull::Actor(actor.get()).teammate) next.push_back(Bits(actor->GetHandle()));
        }
    std::scoped_lock guard{lock};
    providerTeam = std::move(next);
}

void Install()
{
    if (originalUpdate) return;
    const auto status = MH_Initialize();
    if (status != MH_OK && status != MH_ERROR_ALREADY_INITIALIZED) {
        spdlog::error("compass relations: hook initialization failed");
        return;
    }
    REL::Relocation<std::uintptr_t> address{ids::Compass::UpdateEnemyMarkers};
    auto* target = reinterpret_cast<void*>(address.address());
    if (MH_CreateHook(target, &UpdateEnemyMarkers, reinterpret_cast<void**>(&originalUpdate)) != MH_OK ||
        MH_EnableHook(target) != MH_OK) {
        spdlog::error("compass relations: enemy marker hook failed");
        originalUpdate = nullptr;
    }
}

bool Pet(std::uint32_t handle)
{
    std::scoped_lock guard{lock};
    return std::ranges::find(pets, handle) != pets.end();
}

const char* MarkerLook(std::uint32_t handle)
{
    std::scoped_lock guard{lock};
    const auto found = Find(relations, handle);
    return Look(found == relations.end() ? Relation::kNone : found->second);
}
}
