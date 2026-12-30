#include "pch.h"
#include "lists/AreaLoot.h"
#include "lists/Corpses.h"
#include "lists/CorpseHighlight.h"
#include "lists/InventoryEntry.h"
#include "lists/Parts.h"
#include "core/AreaLootRules.h"
#include "GameIDs.h"
#include "hud/Pull.h"
#include "hud/Settings.h"
#include "fusionframework/Hooks.h"

#include <array>
#include <chrono>
#include <limits>
#include <mutex>
#include <unordered_map>

namespace RE {
    // Only forward-declared by CommonLibF4. Layout from ContainerMenuBase::AddEntries / ProcessEvent.
    class InvInterfaceStateChangeEvent {
    public:
        std::uint32_t type;   // 0 entry added, 1 entry removed
        std::uint32_t index;
    };
}

namespace fusionhud::arealoot {
namespace {
    using HandleCtorFn = RE::InventoryInterface::Handle* (*)(RE::InventoryInterface::Handle*, const RE::ObjectRefHandle*, RE::TESBoundObject*);
    using TransferItemFn = std::uint32_t (*)(RE::ContainerMenu*, const RE::InventoryUserUIInterfaceEntry&, std::uint32_t, bool);
    using UpdateListFn = void (*)(RE::ContainerMenu*, bool);
    using Owners = std::unordered_map<std::uint32_t, RE::ObjectRefHandle>;  // inventory handle id -> corpse
    using CountFn = std::uint32_t (*)(const RE::InventoryUserUIInterfaceEntry*);
    using Entry = lists::InventoryEntry;

    auto& Entries(RE::InventoryUserUIInterface& inv) { return lists::InventoryEntries(inv); }

    Settings GetSettings() {
        using clock = std::chrono::steady_clock;
        static Settings settings;
        static clock::time_point nextRead{};
        static std::mutex mutex;
        std::lock_guard lock(mutex);
        if (const auto now = clock::now(); now >= nextRead) {
            nextRead = now + std::chrono::seconds(1);
            const auto fresh = Settings::From(*settings::Effective());
            if (std::exchange(settings, fresh) != fresh)
                spdlog::info("area loot: settings loot={} quick-loot={} stack={} distance={:.0f}", fresh.enabled, fresh.quickLoot,
                             fresh.stackItems, fresh.distance);
        }
        return settings;
    }

    struct Source {
        RE::ObjectRefHandle owner;
        RE::TESBoundObject* object{};
        std::vector<RE::BSTSmartPointer<RE::BGSInventoryItem::Stack>> stacks;
    };
    struct Group {
        std::uint32_t handle;
        std::vector<std::uint16_t> indices;
        std::vector<Source> sources;
    };
    using Groups = std::vector<Group>;
    Groups g_containerGroups, g_quickGroups;
    std::recursive_mutex g_groupsMutex;
    CountFn g_entryCount{};
    thread_local bool g_sourceCounts{};

    struct SourceCounts {
        bool previous{std::exchange(g_sourceCounts, true)};
        ~SourceCounts() { g_sourceCounts = previous; }
    };

    struct SourceEntry : Entry {
        explicit SourceEntry(const Source& source) {
            if (!source.object || source.stacks.empty()) return;
            const auto owner = source.owner.get();
            if (!owner || !owner->inventoryList) return;
            auto* actor = corpses::ResolveActor(*owner);
            if (!actor || !actor->IsDead(true)) return;
            static REL::Relocation<HandleCtorFn> makeHandle{ids::AreaLoot::InventoryHandle_ctor};
            makeHandle(&invHandle, &source.owner, source.object);
            const RE::BSAutoReadLock lock{owner->inventoryList->rwLock};
            const auto* item = RE::BGSInventoryInterface::GetSingleton()->RequestInventoryItem(invHandle.id);
            if (!item) return;
            std::uint32_t index{};
            for (auto* stack = item->stackData.get(); stack; stack = stack->nextStack.get(), ++index) {
                if (stack->count && std::ranges::any_of(source.stacks, [&](const auto& saved) { return saved.get() == stack; }))
                    stackIndex.push_back(static_cast<std::uint16_t>(index));
            }
        }
        ~SourceEntry() { ReleaseHandle(*this); }
        std::uint32_t Count() const { return stackIndex.empty() ? 0 : g_entryCount(&Native()); }
    };

    std::uint32_t SourceCount(const Source& source) { return SourceEntry{source}.Count(); }

    const Group* FindGroup(const Groups& groups, const RE::InventoryUserUIInterfaceEntry& native) {
        const auto& entry = reinterpret_cast<const Entry&>(native);
        const auto found = std::ranges::find_if(groups, [&](const Group& group) {
            return group.handle == entry.invHandle.id && std::ranges::equal(group.indices, entry.stackIndex);
        });
        return found == groups.end() ? nullptr : &*found;
    }

    bool Covers(const RE::InventoryUserUIInterfaceEntry& native, const Group& group) {
        const auto& entry = reinterpret_cast<const Entry&>(native);
        return group.handle == entry.invHandle.id && std::ranges::all_of(group.indices, [&](std::uint16_t index) {
            return std::ranges::find(entry.stackIndex, index) != entry.stackIndex.end();
        });
    }

    // A stacked row's count is the sum of its sources' (display, quantities and Take All read it).
    std::uint32_t EntryCount(const RE::InventoryUserUIInterfaceEntry* entry) {
        if (g_sourceCounts) return g_entryCount(entry);
        std::lock_guard lock(g_groupsMutex);
        const auto* group = FindGroup(g_containerGroups, *entry);
        if (!group) group = FindGroup(g_quickGroups, *entry);
        if (!group) return g_entryCount(entry);
        std::uint64_t count{};
        for (const auto& source : group->sources) count += SourceCount(source);
        return static_cast<std::uint32_t>(std::min(count, std::uint64_t{std::numeric_limits<std::int32_t>::max()}));
    }

    Source CaptureSource(const Entry& entry, RE::ObjectRefHandle ownerHandle) {
        Source source{ownerHandle};
        const auto owner = ownerHandle.get();
        if (!owner || !owner->inventoryList) return source;
        const RE::BSAutoReadLock lock{owner->inventoryList->rwLock};
        const auto* item = RE::BGSInventoryInterface::GetSingleton()->RequestInventoryItem(entry.invHandle.id);
        if (!item) return source;
        source.object = item->object;
        std::uint32_t index{};
        for (auto* stack = item->stackData.get(); stack; stack = stack->nextStack.get(), ++index)
            if (std::ranges::find(entry.stackIndex, index) != entry.stackIndex.end()) source.stacks.emplace_back(stack);
        return source;
    }

    // The engine's UI comparison keeps distinct instances (mods, names, condition) apart.
    bool Matches(const Source& left, const Source& right) {
        if (!left.object || left.object != right.object || left.stacks.empty() || right.stacks.empty()) return false;
        static REL::Relocation<bool (*)(const RE::ExtraDataList*, const RE::ExtraDataList*)> different{ids::AreaLoot::ExtraDataList_CompareForUI};
        return !different(left.stacks.front()->extra.get(), right.stacks.front()->extra.get());
    }

    void StackEntries(RE::InventoryUserUIInterface& inv, const Owners& owners, Groups& groups, bool notify) {
        auto& entries = Entries(inv);
        if (notify)
            for (std::uint32_t i = entries.size(); i > 0; --i) inv.Notify(RE::InvInterfaceStateChangeEvent{1, i - 1});
        for (std::uint32_t i = 0; i < entries.size();) {
            auto& entry = entries[i];
            const auto owner = owners.find(entry.invHandle.id);
            auto source = CaptureSource(entry, owner == owners.end() ? inv.inventoryRef : owner->second);
            const auto match = std::ranges::find_if(groups, [&](const Group& group) { return Matches(group.sources.front(), source); });
            if (match == groups.end()) {
                groups.push_back({entry.invHandle.id, {entry.stackIndex.begin(), entry.stackIndex.end()}, {std::move(source)}});
                ++i;
            } else {
                match->sources.push_back(std::move(source));
                ReleaseHandle(entry);
                entries.erase(entries.begin() + i);
            }
        }
        if (notify)
            for (std::uint32_t i = 0; i < entries.size(); ++i) inv.Notify(RE::InvInterfaceStateChangeEvent{0, i});
    }

    constexpr std::uint32_t kEntryAdded = 0;
    constexpr std::int32_t kModeLoot = 0;  // QuickContainerMode::kLoot

    // HUDQuickContainerDataModel (not in CommonLibF4); offsets checked on AE 1.11.221.
    namespace quick {
        constexpr std::size_t kContainer = 0xD0;   // ObjectRefHandle
        constexpr std::size_t kMode = 0xF4;        // QuickContainerMode
        constexpr std::size_t kDropped = 0xFA;     // bool: the container had dropped weapons to list
        constexpr std::size_t kInterface = 0x1B0;  // InventoryUserUIInterface
        constexpr std::size_t kSelected = 0x274;   // std::int32_t

        template <class T>
        T& at(void* model, std::size_t offset) {
            return *reinterpret_cast<T*>(static_cast<std::byte*>(model) + offset);
        }
    }

    TransferItemFn g_transferItem{};
    REL::Relocation<UpdateListFn> g_updateList;
    Owners g_containerOwners;
    Owners g_quickOwners;
    // Quick Loot is hooked separately; without these hooks its rows would reach a null g_entryCount.
    bool g_hooksInstalled{};
    bool g_quickLootEnabled{true};
    bool g_stackItems{};
    bool g_refreshQuick{};

    // A dead actor's weapon lies in the world; the engine lists it only for the corpse being looted, as a temporary item
    // it adds on open and removes on close. Area loot does the same for the other corpses. Both lists may hold one corpse.
    using Temps = std::vector<RE::ObjectRefHandle>;
    Temps g_containerTemps, g_quickTemps;
    std::unordered_map<std::uint32_t, std::uint32_t> g_tempHolds;  // corpse handle bits -> lists holding it

    void ListDroppedWeapons(RE::Actor& corpse) {
        if (!corpse.extraList) return;
        bool added{};
        struct {
            RE::TESObjectREFR* container;
            bool* added;
        } functor{&corpse, &added};
        static REL::Relocation<void (*)(RE::ExtraDataList*, void*)> addTemp{ids::AreaLoot::AddTempDroppedItems};
        addTemp(corpse.extraList.get(), &functor);
    }

    void HoldDroppedWeapons(RE::Actor& corpse, RE::ObjectRefHandle handle, Temps& temps) {
        temps.push_back(handle);
        if (!g_tempHolds[handle.get_handle()]++) ListDroppedWeapons(corpse);
    }

    void ReleaseDroppedWeapons(Temps& temps) {
        static REL::Relocation<void (*)(RE::TESObjectREFR*)> removeTemp{ids::AreaLoot::TESObjectREFR_RemoveTemporaryInventoryItems};
        for (auto& handle : temps) {
            const auto held = g_tempHolds.find(handle.get_handle());
            if (held == g_tempHolds.end() || --held->second) continue;
            g_tempHolds.erase(held);
            if (const auto ref = handle.get()) removeTemp(ref.get());
        }
        temps.clear();
    }

    // Taking from the transfer menu changes what quick loot should list next time.
    class MenuEvents final : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
    public:
        RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
            if (event.menuName == "ContainerMenu" && !event.opening) {
                std::lock_guard lock(g_groupsMutex);
                g_containerGroups.clear();
                g_containerOwners.clear();
                ReleaseDroppedWeapons(g_containerTemps);
                g_refreshQuick = true;
            }
            return RE::BSEventNotifyControl::kContinue;
        }
    };
    MenuEvents g_menuEvents;

    // Points a take at another corpse. The engine picks a dropped weapon up from the ground only when the container it opened
    // had one; otherwise the listed copy is handed over, and the weapon stays to be listed and taken again.
    class TakeFrom {
    public:
        TakeFrom(RE::ObjectRefHandle& container, bool& dropped, const RE::ObjectRefHandle& owner)
            : container_(container), dropped_(dropped), savedContainer_(container), savedDropped_(std::exchange(dropped, true)) {
            container = owner;
        }
        ~TakeFrom() {
            container_ = savedContainer_;
            dropped_ = savedDropped_;
        }
        TakeFrom(const TakeFrom&) = delete;
        TakeFrom& operator=(const TakeFrom&) = delete;

    private:
        RE::ObjectRefHandle& container_;
        bool& dropped_;
        RE::ObjectRefHandle savedContainer_;
        bool savedDropped_;
    };

    RE::Actor* CorpseFor(const RE::ObjectRefHandle& handle) {
        const auto ref = handle.get();
        if (!ref) return nullptr;
        auto* actor = corpses::ResolveActor(*ref);
        return (actor && actor->IsDead(true)) ? actor : nullptr;
    }

    // The range scan walks every reference in the loaded cells; rebuilds come in bursts, so they share one scan per half second.
    const std::vector<corpses::Corpse>& NearbyCorpses(float distance) {
        static std::vector<corpses::Corpse> found;
        static float scanned{-1.0f};
        static std::chrono::steady_clock::time_point next;
        if (const auto now = std::chrono::steady_clock::now(); now >= next || distance != scanned) {
            found = corpses::Find(distance);
            scanned = distance;
            next = now + std::chrono::milliseconds(500);
        }
        return found;
    }

    // Appends one entry per lootable stack of every other nearby corpse. The engine frees the entries in ClearEntries;
    // the handle constructor registers the inventory agent.
    void InjectForeignEntries(RE::InventoryUserUIInterface& inv, const RE::Actor& target, Owners& owners, Temps& temps, bool notify) {
        static REL::Relocation<HandleCtorFn> makeHandle{ids::AreaLoot::InventoryHandle_ctor};
        owners.clear();
        // Held before the old holds go, so a corpse still in range keeps its weapon without a remove and re-add.
        Temps previous = std::move(temps);
        temps.clear();
        std::size_t added = 0;
        for (const auto& corpse : NearbyCorpses(GetSettings().distance)) {
            const auto owner = corpse.actor.get();
            auto* actor = owner ? owner->As<RE::Actor>() : nullptr;
            if (!actor || actor == &target) continue;
            HoldDroppedWeapons(*actor, corpse.actor, temps);
            pull::LootContainer(actor, actor, false);
            corpses::ForEachLootableStack(*actor, [&](RE::TESBoundObject* object, std::uint32_t stackIndex) {
                auto& entry = Entries(inv).emplace_back();
                makeHandle(&entry.invHandle, &corpse.actor, object);
                if (entry.invHandle.id == 0xFFFFFFFF) {
                    Entries(inv).pop_back();
                    return;
                }
                entry.stackIndex.push_back(static_cast<std::uint16_t>(stackIndex));
                owners[entry.invHandle.id] = corpse.actor;
                if (notify) inv.Notify(RE::InvInterfaceStateChangeEvent{kEntryAdded, static_cast<std::uint32_t>(inv.stackedEntries.size() - 1)});
                ++added;
            });
        }
        ReleaseDroppedWeapons(previous);
        if (added) spdlog::debug("area loot: injected {} foreign entries", added);
    }

    // ContainerMenu::UpdateList (vtable slot 0x20). A full rebuild keeps injected rows and the engine rows consistent;
    // ProcessMessage invokes InvalidateLists right after this.
    void UpdateList(RE::ContainerMenu* menu, bool inContainer) {
        std::lock_guard lock(g_groupsMutex);
        if (inContainer) {
            g_containerGroups.clear();
            g_quickGroups.clear();
            g_refreshQuick = true;
            if (const auto reference = menu->containerRef.get()) pull::LootContainer(reference.get(), CorpseFor(menu->containerRef), true);
            if (auto* opened = CorpseFor(menu->containerRef)) corpses::highlight::Inspected(*opened);
        }
        RE::Actor* corpse = (inContainer && GetSettings().enabled) ? CorpseFor(menu->containerRef) : nullptr;
        if (corpse) menu->partialContainerUpdateList.clear();
        g_updateList(menu, inContainer);
        if (!inContainer) return;
        if (!corpse) {
            g_containerOwners.clear();
            ReleaseDroppedWeapons(g_containerTemps);
            return;
        }
        InjectForeignEntries(menu->containerInv, *corpse, g_containerOwners, g_containerTemps, true);
        if (GetSettings().stackItems) StackEntries(menu->containerInv, g_containerOwners, g_containerGroups, true);
    }

    // TransferItem's answer for an item that is gone. Its 0 (no container) ends the engine's Take All, and another corpse
    // that is gone must not keep the rest from being taken.
    constexpr std::uint32_t kNothingMoved = 1;

    // ContainerMenu::TransferItem reads containerRef for RemoveItem, the pickup event and the 3D refresh of the corpse, so
    // pointing it at the owner for the call makes the engine do the rest.
    std::uint32_t TransferItem(RE::ContainerMenu* menu, const RE::InventoryUserUIInterfaceEntry& entry, std::uint32_t count, bool fromContainer) {
        std::lock_guard lock(g_groupsMutex);
        // Take All merges every row of an item into one entry, which then covers several groups.
        Groups groups;
        if (fromContainer)
            std::ranges::copy_if(g_containerGroups, std::back_inserter(groups), [&](const Group& group) { return Covers(entry, group); });
        if (!groups.empty()) {
            SourceCounts sourceCounts;
            std::uint32_t moved{}, result{};
            for (const auto& group : groups)
                moved += TakeAcrossSources(group.sources, count, SourceCount, [&](const Source& source, std::uint32_t amount) {
                    SourceEntry actual{source};
                    const auto before = actual.Count();
                    const TakeFrom from{menu->containerRef, menu->addedTempItems, source.owner};
                    result = g_transferItem(menu, actual.Native(), amount, true);
                    const auto after = SourceCount(source);
                    return before > after ? before - after : 0u;
                });
            return moved ? 4u : std::max(result, kNothingMoved);
        }
        const auto owner = fromContainer ? g_containerOwners.find(entry.invHandle.id) : g_containerOwners.end();
        if (owner == g_containerOwners.end()) return g_transferItem(menu, entry, count, fromContainer);
        const TakeFrom from{menu->containerRef, menu->addedTempItems, owner->second};
        return std::max(g_transferItem(menu, entry, count, fromContainer), kNothingMoved);
    }

    bool SelectedIsForeign(void* model, RE::ObjectRefHandle& owner) {
        const auto& inv = quick::at<RE::InventoryUserUIInterface>(model, quick::kInterface);
        const auto selected = quick::at<std::int32_t>(model, quick::kSelected);
        if (inv.entriesInvalid || selected < 0 || static_cast<std::uint32_t>(selected) >= inv.stackedEntries.size()) return false;
        const auto it = g_quickOwners.find(inv.stackedEntries[static_cast<std::uint32_t>(selected)].invHandle.id);
        if (it == g_quickOwners.end()) return false;
        owner = it->second;
        return true;
    }
}

void QuickLootUpdate(void* model, const void* target, std::int32_t phase) {
    std::lock_guard lock(g_groupsMutex);
    auto& inv = quick::at<RE::InventoryUserUIInterface>(model, quick::kInterface);
    const bool loot = quick::at<std::int32_t>(model, quick::kMode) == kModeLoot;
    if (phase == 0) {
        if (std::exchange(g_refreshQuick, false)) inv.entriesInvalid = true;
        const bool quickLootEnabled = g_hooksInstalled && GetSettings().QuickLootEnabled();
        const bool stackItems = GetSettings().stackItems;
        if (quickLootEnabled != g_quickLootEnabled || stackItems != g_stackItems) {
            inv.entriesInvalid = true;
            g_quickLootEnabled = quickLootEnabled;
            g_stackItems = stackItems;
        }
        return;
    }
    if (phase == 1) {
        g_quickGroups.clear();
        const auto& handle = *static_cast<const RE::ObjectRefHandle*>(target);
        // The engine has just listed the new target's own dropped weapon. If the last list held that corpse too, the release
        // takes both listings away, so one goes back.
        const bool held = std::ranges::contains(g_quickTemps, handle);
        ReleaseDroppedWeapons(g_quickTemps);
        if (auto* corpse = held ? CorpseFor(handle) : nullptr) ListDroppedWeapons(*corpse);
        if (loot) {
            if (const auto reference = handle.get()) pull::LootContainer(reference.get(), CorpseFor(handle), true);
            if (auto* opened = CorpseFor(handle)) corpses::highlight::Inspected(*opened);
        }
        return;
    }
    g_quickOwners.clear();
    if (!loot) return;
    if (auto* corpse = CorpseFor(inv.inventoryRef)) {
        if (g_quickLootEnabled) InjectForeignEntries(inv, *corpse, g_quickOwners, g_quickTemps, false);
        if (g_quickLootEnabled && g_stackItems) StackEntries(inv, g_quickOwners, g_quickGroups, false);
    }
}

bool QuickLootTake(void* model) {
    std::lock_guard lock(g_groupsMutex);
    if (quick::at<std::int32_t>(model, quick::kMode) != kModeLoot) return false;
    auto& inv = quick::at<RE::InventoryUserUIInterface>(model, quick::kInterface);
    auto& selected = quick::at<std::int32_t>(model, quick::kSelected);
    auto& container = quick::at<RE::ObjectRefHandle>(model, quick::kContainer);
    auto& dropped = quick::at<bool>(model, quick::kDropped);
    if (!inv.entriesInvalid && selected >= 0 && static_cast<std::uint32_t>(selected) < inv.stackedEntries.size()) {
        if (const auto* found = FindGroup(g_quickGroups, inv.stackedEntries[selected])) {
            const auto group = *found;
            const auto savedSelection = selected;
            SourceCounts sourceCounts;
            for (const auto& source : group.sources) {
                SourceEntry actual{source};
                if (!actual.Count()) continue;
                auto& row = Entries(inv)[savedSelection];
                std::swap(row, static_cast<Entry&>(actual));
                const TakeFrom from{container, dropped, source.owner};
                selected = savedSelection;
                inv.entriesInvalid = false;
                quickloot::TakeSelected(model);
                std::swap(row, static_cast<Entry&>(actual));
            }
            selected = savedSelection;
            inv.entriesInvalid = true;
            return true;
        }
    }
    RE::ObjectRefHandle owner;
    if (!SelectedIsForeign(model, owner)) return false;
    const TakeFrom from{container, dropped, owner};
    quickloot::TakeSelected(model);
    return true;
}

std::vector<RE::BSTSmartPointer<RE::BGSInventoryItem::Stack>> QuickLootStacks(const RE::InventoryUserUIInterfaceEntry& entry) {
    std::lock_guard lock(g_groupsMutex);
    std::vector<RE::BSTSmartPointer<RE::BGSInventoryItem::Stack>> stacks;
    if (const auto* group = FindGroup(g_quickGroups, entry))
        for (const auto& source : group->sources) stacks.insert(stacks.end(), source.stacks.begin(), source.stacks.end());
    return stacks;
}

float Distance() { return GetSettings().distance; }

// The hooks are always installed; [AreaLoot] is read per menu update so the settings apply live.
void Install() {
    const std::array<fusionframework::hooks::Hook, 2> hooks{{
        {ids::QuickLoot::EntryCount, reinterpret_cast<void*>(&EntryCount), reinterpret_cast<void**>(&g_entryCount)},
        {ids::AreaLoot::ContainerMenu_TransferItem, reinterpret_cast<void*>(&TransferItem), reinterpret_cast<void**>(&g_transferItem)},
    }};
    if (!fusionframework::hooks::Install(hooks, "area loot")) return;
    ArmAndWrite(REL::Relocation<std::uintptr_t>{RE::VTABLE::ContainerMenu[0]}, 0x20, g_updateList, UpdateList);
    if (auto* ui = RE::UI::GetSingleton()) ui->RegisterSink<RE::MenuOpenCloseEvent>(&g_menuEvents);
    GetSettings();
    g_hooksInstalled = true;
    spdlog::info("area loot: hooks installed");
}

void BeforeLoad() {
    std::lock_guard lock(g_groupsMutex);
    g_containerGroups.clear();
    g_quickGroups.clear();
    g_containerOwners.clear();
    g_quickOwners.clear();
    g_containerTemps.clear();
    g_quickTemps.clear();
    g_tempHolds.clear();
}
}
