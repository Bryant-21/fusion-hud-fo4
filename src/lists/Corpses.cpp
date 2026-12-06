#include "pch.h"
#include "lists/Corpses.h"
#include "lists/CorpseHighlight.h"
#include "GameIDs.h"
#include "fusionframework/Task.h"

#include <atomic>
#include <chrono>
#include <mutex>
#include <unordered_map>
#include <utility>

namespace fusionhud::corpses {
namespace {
    using IsValidItemFn = bool (*)(const RE::BGSInventoryItem&, std::uint32_t);
    constexpr std::uint32_t kCapsFormID = 0x0000000F;

    // ExtraAshPileRef (EXTRA_DATA_TYPE::kAshpileRef): the pile's link to the actor it stands for.
    struct AshPileExtra : RE::BSExtraData {
        RE::ObjectRefHandle actor;  // 18
    };
    static_assert(offsetof(AshPileExtra, actor) == 0x18);

    bool IsValidStack(const RE::BGSInventoryItem& item, std::uint32_t stackIndex) {
        static REL::Relocation<IsValidItemFn> isValid{ids::AreaLoot::InventoryUserUIUtils_IsValidItem};
        return isValid(item, stackIndex) || item.object->formID == kCapsFormID;
    }

    // Every corpse within `radius`, one per actor (an ash/goo pile stands in as its visual), loot or not.
    template <class Admit>
    std::vector<Corpse> Scan(float radius, Admit&& admit) {
        std::vector<Corpse> out;
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* tes = RE::TES::GetSingleton();
        if (!player || !tes || radius <= 0.0F) return out;
        std::unordered_map<std::uint32_t, std::size_t> byActor;
        tes->ForEachReferenceInRange(player, radius, [&](RE::TESObjectREFR* ref) {
            using Result = RE::BSContainer::ForEachResult;
            if (!ref || ref == player) return Result::kContinue;
            auto* actor = ResolveActor(*ref);
            if (!actor || !actor->IsDead(true) || actor->IsDeleted()) return Result::kContinue;
            const bool viaPile = actor != ref;
            if (!viaPile && actor->IsDisabled()) return Result::kContinue;  // a hidden corpse without a pile
            if (const auto known = byActor.find(actor->formID); known != byActor.end()) {
                if (viaPile) out[known->second].visual = ref->GetHandle();
                return Result::kContinue;
            }
            if (!admit(*actor)) return Result::kContinue;
            byActor.emplace(actor->formID, out.size());
            out.push_back(Corpse{actor->GetHandle(), ref->GetHandle(), player->GetPosition().GetDistance(ref->GetPosition())});
            return Result::kContinue;
        });
        return out;
    }

    std::atomic_bool g_markers{};
    std::atomic<Filter> g_filter{Filter::kAll};
    std::atomic_bool g_highlight{};
    std::atomic<float> g_highlightRadius{};

    std::mutex g_cacheMutex;
    MarkerCache g_cache;
    std::vector<std::uint32_t> g_marked;  // under g_cacheMutex
    std::chrono::steady_clock::time_point g_nextScan{};
    std::chrono::steady_clock::time_point g_lastScan{};
    std::chrono::steady_clock::time_point g_rescanUntil{};  // after a death: ash and goo piles appear a moment later
    RE::NiPoint3 g_scanOrigin{};
    float g_scanRadius{};

    bool Tracking() { return g_markers || g_highlight; }

    // Under g_cacheMutex.
    void Reset() {
        g_cache.Clear();
        g_marked.clear();
        g_nextScan = {};
        g_lastScan = {};
        g_rescanUntil = {};
    }

    // Under g_cacheMutex. The range scan walks every reference in the loaded cells, so it runs only when corpses could
    // have changed.
    bool ScanDue(std::chrono::steady_clock::time_point now, const RE::NiPoint3& origin, float radius) {
        using namespace std::chrono_literals;
        constexpr float kMoved = 512.0F;
        if (now < g_nextScan) return false;
        return g_lastScan == std::chrono::steady_clock::time_point{} || now < g_rescanUntil || now - g_lastScan >= 10s ||
               radius != g_scanRadius || origin.GetDistance(g_scanOrigin) >= kMoved;
    }

    float CompassRange() {
        static REL::Relocation<float (*)()> range{ids::Compass::HostileEnemyMaxDistance};
        return range();
    }

    bool LootOf(std::uint32_t formID) {
        auto* actor = RE::TESForm::GetFormByID<RE::Actor>(formID);
        return actor && HasLoot(*actor);
    }

    // Game thread, four times a second while the markers or the highlight are on.
    void Tick() {
        if (!Tracking()) return;
        const auto now = std::chrono::steady_clock::now();
        const float compassRange = g_markers ? CompassRange() : 0.0F;
        const float radius = std::max(compassRange, g_highlight ? g_highlightRadius.load() : 0.0F);
        auto* player = RE::PlayerCharacter::GetSingleton();
        const auto origin = player ? player->GetPosition() : RE::NiPoint3{};
        std::scoped_lock lock{g_cacheMutex};
        if (ScanDue(now, origin, radius)) {
            g_nextScan = now + std::chrono::seconds(1);
            g_lastScan = now;
            g_scanOrigin = origin;
            g_scanRadius = radius;
            std::vector<Sighting> inRange;
            for (auto& corpse : Scan(radius, [](RE::Actor&) { return true; }))
                if (const auto actor = corpse.actor.get()) inRange.push_back({actor->formID, corpse.visual.get_handle(), corpse.distance});
            g_cache.Refresh(inRange, LootOf);
        } else
            g_cache.RefreshInvalidated(LootOf);
        g_marked = g_markers ? g_cache.Marked(g_filter, compassRange) : std::vector<std::uint32_t>{};
    }

    // IsPlayerTeammate's bit on OG and AE (CompassRelations reads it the same way).
    bool PlayerTeammate(const RE::Actor& actor) { return (actor.niFlags.flags & (1U << 26)) != 0; }

    class Deaths final : public RE::BSTEventSink<RE::TESDeathEvent> {
    public:
        RE::BSEventNotifyControl ProcessEvent(const RE::TESDeathEvent& event, RE::BSTEventSource<RE::TESDeathEvent>*) override {
            if (!Tracking() || !event.dead || !event.actorDying) return RE::BSEventNotifyControl::kContinue;
            const auto* player = RE::PlayerCharacter::GetSingleton();
            const auto* killer = event.actorKiller.get();
            const auto* killerActor = killer ? killer->As<RE::Actor>() : nullptr;
            const bool teamKill = killer && (killer == player || (killerActor && PlayerTeammate(*killerActor)));
            {
                std::scoped_lock lock{g_cacheMutex};
                g_cache.RecordDeath(event.actorDying->formID, teamKill);
                g_rescanUntil = std::chrono::steady_clock::now() + std::chrono::seconds(3);
            }
            highlight::OnDeath(event.actorDying->formID);
            return RE::BSEventNotifyControl::kContinue;
        }
    };
    Deaths g_deaths;

    // Area loot, quick loot, the transfer menu and scripts all take through the container: its marker re-checks.
    class ContainerChanges final : public RE::BSTEventSink<RE::TESContainerChangedEvent> {
    public:
        RE::BSEventNotifyControl ProcessEvent(const RE::TESContainerChangedEvent& event,
                                              RE::BSTEventSource<RE::TESContainerChangedEvent>*) override {
            if (!Tracking() || !event.oldContainerFormID) return RE::BSEventNotifyControl::kContinue;
            std::scoped_lock lock{g_cacheMutex};
            g_cache.Invalidate(event.oldContainerFormID);
            return RE::BSEventNotifyControl::kContinue;
        }
    };
    ContainerChanges g_containerChanges;
}

RE::Actor* ResolveActor(RE::TESObjectREFR& ref) {
    if (auto* actor = ref.As<RE::Actor>()) return actor;
    const auto* extra = ref.extraList ? ref.extraList->GetByType(RE::EXTRA_DATA_TYPE::kAshpileRef) : nullptr;
    if (!extra) return nullptr;
    const auto target = static_cast<const AshPileExtra*>(extra)->actor.get();
    return target ? target->As<RE::Actor>() : nullptr;
}

void ForEachLootableStack(RE::Actor& actor, const StackFn& fn) {
    auto* list = actor.inventoryList;
    if (!list) return;
    std::vector<std::pair<RE::TESBoundObject*, std::uint32_t>> stacks;
    list->rwLock.lock_read();
    for (const auto& item : list->data) {
        if (!item.object) continue;
        std::uint32_t index = 0;
        for (const auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get(), ++index)
            if (stack->count > 0 && IsValidStack(item, index)) stacks.emplace_back(item.object, index);
    }
    list->rwLock.unlock_read();
    for (const auto& [object, index] : stacks) fn(object, index);
}

bool HasLoot(RE::Actor& actor) {
    bool found = false;
    ForEachLootableStack(actor, [&](RE::TESBoundObject*, std::uint32_t) { found = true; });
    return found;
}

std::vector<Corpse> Find(float radius) {
    return Scan(radius, [](RE::Actor& actor) { return HasLoot(actor); });
}

void Configure(bool markers, Filter filter) {
    g_filter = filter;
    if (g_markers.exchange(markers) == markers || Tracking()) return;
    std::scoped_lock lock{g_cacheMutex};
    Reset();
}

void Track(bool highlight, float radius) {
    g_highlightRadius = radius;
    if (g_highlight.exchange(highlight) == highlight || Tracking()) return;
    std::scoped_lock lock{g_cacheMutex};
    Reset();
}

std::vector<Sighting> Highlighted(Filter filter) {
    if (!g_highlight) return {};
    std::scoped_lock lock{g_cacheMutex};
    return g_cache.Lootable(filter, g_highlightRadius);
}

std::vector<std::uint32_t> Markers() {
    if (!g_markers) return {};
    std::scoped_lock lock{g_cacheMutex};
    return g_marked;
}

void Install() {
    if (const auto source = RE::TESDeathEvent::GetEventSource()) source->RegisterSink(&g_deaths);
    if (const auto source = RE::TESContainerChangedEvent::GetEventSource()) source->RegisterSink(&g_containerChanges);
    fusionframework::task::Every(std::chrono::milliseconds(250), [] { return Tracking(); }, Tick);
}

void BeforeLoad() {
    std::scoped_lock lock{g_cacheMutex};
    Reset();
}
}
