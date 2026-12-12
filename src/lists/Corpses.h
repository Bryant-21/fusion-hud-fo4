#pragma once
#include "core/AreaLootRules.h"

#include <cstdint>
#include <functional>
#include <vector>

namespace fusionhud::corpses {
    struct Corpse {
        RE::ObjectRefHandle actor;
        RE::ObjectRefHandle visual;  // the actor, or its ash/goo pile
        float distance{};
    };
    using StackFn = std::function<void(RE::TESBoundObject* object, std::uint32_t stackIndex)>;

    // The dead actor behind a reference: the actor itself or the target of its ash-pile extra.
    RE::Actor* ResolveActor(RE::TESObjectREFR& ref);
    // The stacks the inventory UI would list for the corpse (the engine's validity rule; caps always count).
    void ForEachLootableStack(RE::Actor& actor, const StackFn& fn);
    bool HasLoot(RE::Actor& actor);
    // Main thread. Corpses with loot or a dropped weapon.
    std::vector<Corpse> Find(float radius);

    void Configure(bool markers, Filter filter);
    // Handle bits of the visual references. Any thread.
    std::vector<std::uint32_t> Markers();

    // While on, the range scan also covers `radius`. Any thread.
    void Track(bool highlight, float radius);
    // As of the last scan. Any thread.
    std::vector<Sighting> Highlighted(Filter filter);

    void Install();
    void BeforeLoad();
}
