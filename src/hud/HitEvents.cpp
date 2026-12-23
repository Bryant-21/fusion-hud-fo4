#include "pch.h"
#include "hud/HitEvents.h"
#include "hud/DamageNumbersState.h"
#include "hud/Nameplates.h"
#include "core/EdgeFlashRules.h"
#include "fusionhud/ViewYaw.h"
#include <RE/B/BGSBodyPart.h>
#include <RE/T/TESDeathEvent.h>
#include <chrono>
#include <mutex>

namespace fusionhud::hits {
namespace {
std::mutex mutex;
fusionui::core::hud::HitClock clock;
edgeflash::Flash edgeFlash;
double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

class Watch final : public RE::BSTEventSink<RE::TESHitEvent>, public RE::BSTEventSink<RE::TESDeathEvent> {
public:
    RE::BSEventNotifyControl ProcessEvent(const RE::TESHitEvent& event, RE::BSTEventSource<RE::TESHitEvent>*) override
    {
        if (!event.usesHitData) return RE::BSEventNotifyControl::kContinue;
        const auto* player = RE::PlayerCharacter::GetSingleton();
        const auto& hit = event.hitData;
        auto* actor = event.target ? event.target->As<RE::Actor>() : nullptr;
        const auto victim = hit.target.get();  // held: the victim's last reference can drop during dispatch
        if (!actor) actor = victim.get();  // player hits carry the victim only in HitData
        const bool playerCaused = player && (event.cause.get() == player || hit.aggressor.get().get() == player);
        if (player && actor == player && !playerCaused && damage::ValidHit(true, true, true, false, hit.flags.underlying(), hit.healthDamage)) {
            const auto aggressor = hit.aggressor.get();
            const RE::TESObjectREFR* attacker = event.cause ? event.cause.get() : aggressor.get();
            if (attacker) {
                const auto& from = player->data.location;
                const auto& to = attacker->data.location;
                const auto edges = edgeflash::Edges(edgeflash::Bearing(from.x, from.y, ViewYaw(*player), to.x, to.y));
                std::scoped_lock lock(mutex);
                edgeFlash.Hit(Now(), edges);
            }
        }
        if (damage::ValidHit(true, true, actor != nullptr, actor == player, hit.flags.underlying(), hit.healthDamage) &&
            nameplates::AfterDamage())
            if (const auto* tasks = F4SE::GetTaskInterface()) {
                const auto aggressor = hit.aggressor.get();
                RE::TESObjectREFR* striker = event.cause ? event.cause.get() : aggressor.get();
                tasks->AddTask([victim = actor->GetHandle(), attacker = striker ? striker->GetHandle() : RE::ObjectRefHandle{}] {
                    const auto target = victim.get();
                    const auto source = attacker.get();
                    if (auto* hurt = target ? target->As<RE::Actor>() : nullptr)
                        nameplates::Struck(*hurt, source ? source->As<RE::Actor>() : nullptr);
                });
            }
        if (!damage::ValidHit(true, playerCaused, actor != nullptr, actor == player, hit.flags.underlying(), hit.healthDamage))
            return RE::BSEventNotifyControl::kContinue;
        const double at = Now();
        {
            // The killing blow's hit event can come after the death event, on an already dead victim: it still pairs with the kill.
            std::scoped_lock lock(mutex);
            clock.Struck(at, actor->GetFormID());
        }
        if (actor->IsDead(false)) return RE::BSEventNotifyControl::kContinue;
        // Critical as the damage numbers' crit style: FO4 rarely sets kCritical; sneak attacks and weak spots count too.
        const bool critical = hit.flags.any(RE::HitData::Flag::kCritical, RE::HitData::Flag::kSneakAttack);
        // The limb's damage multiplier is read on the main thread, as the damage numbers do.
        if (const auto* tasks = F4SE::GetTaskInterface())
            tasks->AddTask([at, critical, handle = actor->GetHandle(), limb = hit.damageLimb.underlying()] {
                bool weakSpot = false;
                const auto target = handle.get();
                if (auto* victim = target ? target->As<RE::Actor>() : nullptr)
                    if (const auto* parts = victim->GetBodyPartData(); parts && limb < std::size(parts->partArray))
                        if (const auto* part = parts->partArray[limb]) weakSpot = std::isfinite(part->data.damageMult) && part->data.damageMult > 1;
                std::scoped_lock lock(mutex);
                clock.Hit(at, critical || weakSpot, weakSpot);
            });
        return RE::BSEventNotifyControl::kContinue;
    }

    RE::BSEventNotifyControl ProcessEvent(const RE::TESDeathEvent& event, RE::BSTEventSource<RE::TESDeathEvent>*) override
    {
        // Both the dying (dead = false) and the dead event come through; whichever lies within the window of the player's hit pairs.
        if (event.actorDying) {
            const bool playerKiller = event.actorKiller && event.actorKiller.get() == RE::PlayerCharacter::GetSingleton();
            std::scoped_lock lock(mutex);
            clock.Death(Now(), event.actorDying->GetFormID(), playerKiller);
        }
        return RE::BSEventNotifyControl::kContinue;
    }
};
Watch watch;
}

extern "C" __declspec(dllexport) void FUSIONHUD_VehicleHit()
{
    std::scoped_lock lock(mutex);
    clock.Hit(Now(), false, false);
}

void Install()
{
    auto* hitSource = RE::TESHitEvent::GetEventSource();
    auto* deathSource = RE::TESDeathEvent::GetEventSource();
    if (hitSource) hitSource->RegisterSink(&watch);
    if (deathSource) deathSource->RegisterSink(static_cast<RE::BSTEventSink<RE::TESDeathEvent>*>(&watch));
    spdlog::info("hit markers: hit sink {}, death sink {}", hitSource ? "registered" : "MISSING", deathSource ? "registered" : "MISSING");
}

std::array<float, 4> EdgeFlash()
{
    std::scoped_lock lock(mutex);
    return edgeFlash.At(Now());
}

fusionui::core::hud::HitAges Ages(bool kills)
{
    std::scoped_lock lock(mutex);
    return clock.At(Now(), kills);
}
}
