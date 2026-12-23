#include "pch.h"
#include "hud/DamageNumbers.h"
#include "hud/DamageNumbersState.h"
#include "GameIDs.h"
#include <RE/B/BGSBodyPart.h>
#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>

namespace fusionhud::damage {
namespace {
using Clock = std::chrono::steady_clock;
std::mutex mutex;
State state;
double Now() { return std::chrono::duration<double>(Clock::now().time_since_epoch()).count(); }
std::atomic_int diagHits{};

// Actor::DoDamage scales the player's hits by the difficulty after the hit event, so HitData does not have it yet.
float DifficultyAdjusted(RE::Actor& target, float damage)
{
    using Adjust = float (*)(RE::Actor*, float);
    static REL::Relocation<Adjust> adjust{ids::Damage::DifficultyLevelAdjustHealthModifier};
    return adjust(&target, damage);
}

class HitWatch final : public RE::BSTEventSink<RE::TESHitEvent> {
public:
    RE::BSEventNotifyControl ProcessEvent(const RE::TESHitEvent& event, RE::BSTEventSource<RE::TESHitEvent>*) override
    {
        std::uint64_t generation;
        {
            std::scoped_lock lock(mutex);
            if (!state.Enabled()) return RE::BSEventNotifyControl::kContinue;
            generation = state.Generation();
        }
        if (!event.usesHitData) return RE::BSEventNotifyControl::kContinue;
        const auto* player = RE::PlayerCharacter::GetSingleton();
        const auto& hit = event.hitData;
        auto* actor = event.target ? event.target->As<RE::Actor>() : nullptr;
        // Player hits arrive without an actor in event.target; HitData carries the victim's handle as well.
        const auto victim = hit.target.get();
        const bool eventActor = actor != nullptr;
        if (!actor) actor = victim.get();
        const bool playerCaused = player && (event.cause.get() == player || hit.aggressor.get().get() == player);
        if (playerCaused && diagHits.fetch_add(1) < 30)
            spdlog::info("damage numbers (diag): hit uses={} target={} type={} eventActor={} handleActor={} self={} flags={:#x} health={} total={} impact=({},{},{})",
                event.usesHitData, event.target ? event.target->GetFormID() : 0, event.target ? int(event.target->GetFormType()) : -1,
                eventActor, victim.get() != nullptr, actor == player, hit.flags.underlying(), hit.healthDamage, hit.totalDamage,
                reinterpret_cast<const float*>(&hit.impactData)[0], reinterpret_cast<const float*>(&hit.impactData)[1],
                reinterpret_cast<const float*>(&hit.impactData)[2]);
        if (!ValidHit(true, playerCaused, actor && !actor->IsDead(false), actor == player, hit.flags.underlying(), hit.healthDamage))
            return RE::BSEventNotifyControl::kContinue;
        Point impact;
        // CommonLib's DamageImpactData omits public access; its first member is the world-space location.
        static_assert(sizeof(RE::DamageImpactData) == 0x40 && sizeof(Point) == 12);
        std::memcpy(&impact, &hit.impactData, sizeof(impact));
        const bool bonus = hit.flags.any(RE::HitData::Flag::kCritical, RE::HitData::Flag::kSneakAttack);
        const bool resisted = Resisted(hit.totalDamage, hit.healthDamage);
        if (const auto* tasks = F4SE::GetTaskInterface()) tasks->AddTask(
            [generation, handle = actor->GetHandle(), impact, value = DifficultyAdjusted(*actor, hit.healthDamage), bonus, resisted,
             limb = hit.damageLimb.underlying(), started = Now()]() mutable {
                const auto target = handle.get();
                auto* targetActor = target ? target->As<RE::Actor>() : nullptr;
                if (!targetActor) return;
                if (!std::isfinite(impact.x) || !std::isfinite(impact.y) || !std::isfinite(impact.z) ||
                    (impact.x == 0 && impact.y == 0 && impact.z == 0)) {
                    const auto* model = target->Get3D();
                    if (!model) return;
                    const auto center = model->worldBound.center;
                    impact = {center.x, center.y, center.z};
                }
                bool enhanced = bonus;
                if (const auto* parts = targetActor->GetBodyPartData(); parts && limb < std::size(parts->partArray)) {
                    const auto* part = parts->partArray[limb];
                    enhanced = enhanced || (part && std::isfinite(part->data.damageMult) && part->data.damageMult > 1);
                }
                std::scoped_lock lock(mutex);
                const bool pushed = state.Push(generation, started, value, enhanced, impact, resisted);
                if (diagHits.load() <= 31)
                    spdlog::info("damage numbers (diag): push {} (generation {} now {}, enabled {})", pushed, generation,
                        state.Generation(), state.Enabled());
            });
        return RE::BSEventNotifyControl::kContinue;
    }
};
HitWatch watch;
}

void Install()
{
    auto* source = RE::TESHitEvent::GetEventSource();
    if (source) source->RegisterSink(&watch);
    spdlog::info("damage numbers (diag): hit sink {}", source ? "registered" : "MISSING");
}
void SetEnabled(bool enabled) { std::scoped_lock lock(mutex); state.Enable(enabled); }
bool Enabled() { std::scoped_lock lock(mutex); return state.Enabled(); }
void Clear() { std::scoped_lock lock(mutex); state.Clear(); }

std::vector<Number> Numbers()
{
    const double now = Now();
    std::scoped_lock lock(mutex);
    state.Expire(now);
    std::vector<Number> numbers;
    for (const auto& hit : state.Entries())
        numbers.push_back({hit.world, hit.value, hit.bonus, hit.resisted, static_cast<float>(std::max(0.0, now - hit.started)), hit.id});
    return numbers;
}
}
