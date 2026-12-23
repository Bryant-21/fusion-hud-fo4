#include "pch.h"
#include "lists/Lists.h"
#include "lists/AreaLoot.h"
#include "lists/InventoryEntry.h"
#include "lists/ItemSorter.h"
#include "lists/RowIcon.h"
#include "lists/Parts.h"
#include "lists/Typing.h"
#include "GameIDs.h"
#include "fusionframework/Hooks.h"
#include "fusionframework/Items.h"
#include "fusionui/fo4/MenuRefs.h"
#include "hud/HudCapture.h"
#include "hud/ItemIcons.h"
#include "hud/ItemTint.h"
#include "hud/HudRules.h"
#include "hud/HoverItem.h"
#include "hud/Pull.h"

#include <RE/T/TESWeightForm.h>

#include <atomic>
#include <format>
#include <mutex>

namespace fusionhud::quickloot {
    namespace {
        using Value = Scaleform::GFx::Value;
        namespace menurefs = fusionui::fo4::menurefs;

        using Entry = lists::InventoryEntry;
        auto& Entries(RE::InventoryUserUIInterface& inventory) { return lists::InventoryEntries(inventory); }
        const auto& Indices(const RE::InventoryUserUIInterfaceEntry& entry) {
            return reinterpret_cast<const RE::BSTSmallArray<std::uint16_t, 4>&>(entry.stackIndex);
        }

        // HUDQuickContainerDataModel (not in CommonLibF4); offsets checked on AE 1.11.221.
        constexpr std::size_t kMode = 0xF4;        // QuickContainerMode
        constexpr std::size_t kInterface = 0x1B0;  // InventoryUserUIInterface
        constexpr std::size_t kFirstShown = 0x270; // std::int32_t, the first row PopulateItemList copies
        constexpr std::size_t kSelected = 0x274;   // std::int32_t
        constexpr std::int32_t kModeLoot = 0;
        constexpr std::int32_t kModeTurret = 3;
        std::atomic_int g_mode{-1};
        template <class T>
        T& At(void* model, std::size_t offset) {
            return *reinterpret_cast<T*>(static_cast<std::byte*>(model) + offset);
        }

        using UpdateFn = void (*)(void*, const RE::ObjectRefHandle*, bool);
        using ModelFn = void (*)(void*);
        using PopulateList = void (*)(void*, RE::BSTSmallArray<RE::InventoryItemDisplayData, 5>&);
        using CountFn = std::uint32_t (*)(const RE::InventoryUserUIInterfaceEntry*);
        UpdateFn g_update{};
        ModelFn g_take{};
        ModelFn g_activate{};
        PopulateList g_populateList{};
        constexpr std::uint32_t kCapsFormID = 0x0000000F;

        // A row is known by the stacks it lists, held so a taken one cannot be reused for another row. Handle ids are re-issued
        // by every rebuild, a taken stack shifts the indices after it and the item's address moves with the container's
        // array, so none of those can find the row again.
        struct RowKey {
            const RE::TESBoundObject* object{};
            std::vector<RE::BSTSmartPointer<RE::BGSInventoryItem::Stack>> stacks;
            bool Same(const RowKey& other) const {
                return object && object == other.object && std::ranges::any_of(stacks, [&](const auto& stack) {
                           return std::ranges::any_of(other.stacks, [&](const auto& theirs) { return theirs.get() == stack.get(); });
                       });
            }
        };
        std::vector<RowKey> g_rowKeys;

        std::mutex g_mutex;
        std::string g_query;
        std::uint64_t g_queryRevision{};
        std::string g_signature;

        // The rows the HUD draws, from PopulateItemList's own window over the arranged list (main thread); g_top is its
        // first row.
        std::mutex g_rowsMutex;
        std::optional<std::vector<hudcapture::LootRow>> g_panel;
        int g_top{};
        // The shown rows that drew their own render: asked again when a render finishes, in case a full queue dropped one.
        struct Shown {
            RE::TESBoundObject* object;
            RE::BSTSmartPointer<RE::ExtraDataList> extra;
        };
        std::vector<Shown> g_shown;
        std::uint64_t g_iconRevision{};

        std::uint32_t Count(const RE::InventoryUserUIInterfaceEntry& entry) {
            static REL::Relocation<CountFn> count{ids::QuickLoot::EntryCount};
            return count(&entry);
        }

        const RE::BGSInventoryItem* ItemOf(const RE::InventoryUserUIInterfaceEntry& entry) {
            const auto* inventory = RE::BGSInventoryInterface::GetSingleton();
            return inventory ? inventory->RequestInventoryItem(entry.invHandle.id) : nullptr;
        }

        const RE::BGSInventoryItem::Stack* StackAt(const RE::BGSInventoryItem& item, std::uint32_t index) {
            const auto* stack = item.stackData.get();
            for (; stack && index; --index) stack = stack->nextStack.get();
            return stack;
        }

        RowKey KeyOf(const Entry& entry) {
            RowKey key;
            const auto* item = ItemOf(entry.Native());
            if (!item) return key;
            key.object = item->object;
            for (const auto index : entry.stackIndex)
                if (const auto* stack = StackAt(*item, index)) key.stacks.emplace_back(const_cast<RE::BGSInventoryItem::Stack*>(stack));
            auto merged = arealoot::QuickLootStacks(entry.Native());
            key.stacks.insert(key.stacks.end(), merged.begin(), merged.end());
            return key;
        }

        void ResetSearch() {
            // Stopping an open search runs its Changed callback, which takes g_mutex itself.
            lists::typing::Stop(lists::typing::Target::QuickLoot);
            std::lock_guard lock(g_mutex);
            g_query.clear();
            ++g_queryRevision;
        }

        // Keys stay ordinary rows: a folded key leaves the native list, so taking everything would leave it behind.
        void Arrange(RE::InventoryUserUIInterface& inventory, std::int32_t& selected, std::int32_t previous, bool sameList) {
            const auto options = lists::Settings();
            if (inventory.stackedEntries.empty()) {
                g_rowKeys.clear();
                return;
            }
            const bool enhanced = options.enabled && options.quickLoot;
            const auto order = enhanced ? lists::StartOrder(lists::Scope::QuickLoot) : lists::Order{};
            std::string query;
            {
                std::lock_guard lock(g_mutex);
                query = enhanced && options.search ? g_query : "";
            }
            struct Arranged {
                Entry entry;
                std::string name;
                lists::Stats stats;
                int group;
                int pin;
            };
            std::vector<Arranged> rows;
            auto hud = RE::UI::GetSingleton() ? menurefs::Get<RE::HUDMenu>() : nullptr;
            for (auto& entry : Entries(inventory)) {
                const auto& native = reinterpret_cast<const RE::InventoryUserUIInterfaceEntry&>(entry);
                const auto* item = ItemOf(native);
                const auto index = entry.stackIndex.empty() ? 0u : entry.stackIndex[0];
                const char* name = item ? item->GetDisplayFullName(index) : "";
                const auto sorted = itemsorter::Of(item ? item->object : nullptr, name ? name : "");
                if (!lists::Matches(sorted.name, query)) {
                    lists::ReleaseHandle(entry);
                    continue;
                }
                const bool numeric = enhanced && order.sort >= lists::Sort::Weight;
                auto stats = item && numeric ? lists::StackStats(*item, index, std::nullopt, hud && hud->uiMovie ? hud->uiMovie.get() : nullptr)
                                             : lists::Stats{};
                const auto count = Count(native);
                lists::SetCount(stats, count);
                const auto* stack = item ? StackAt(*item, index) : nullptr;
                const int pin = !stack || !item->object ? quicklootrules::kUnpinned
                                                        : quicklootrules::PinRank(options.pins,
                                                                                  options.pins.quest && const_cast<RE::BGSInventoryItem*>(item)->IsQuestObject(index),
                                                                                  options.pins.legendary && fusionframework::items::ReadLegendary(item->object, stack->extra.get()) > 0,
                                                                                  item->object->formID == kCapsFormID, item->object->Is(RE::ENUM_FORM_ID::kAMMO));
                rows.push_back({entry, lists::NameKey(sorted.name), stats, enhanced ? sorted.group : itemsorter::kNoGroup, pin});
            }
            if (order.sort == lists::Sort::Name)
                std::stable_sort(rows.begin(), rows.end(), [&](const auto& a, const auto& b) { return order.descending ? a.name > b.name : a.name < b.name; });
            else if (order.sort != lists::Sort::Game)
                std::stable_sort(rows.begin(), rows.end(), [&](const auto& a, const auto& b) {
                    return lists::Before(lists::Key(a.stats, order.sort), lists::Key(b.stats, order.sort), order.descending);
                });
            if (lists::ByCategory(order)) std::ranges::stable_sort(rows, {}, &Arranged::group);
            std::ranges::stable_sort(rows, {}, &Arranged::pin);
            Entries(inventory).clear();
            std::vector<RowKey> keys;
            keys.reserve(rows.size());
            for (const auto& row : rows) {
                Entries(inventory).push_back(row.entry);
                keys.push_back(KeyOf(row.entry));
            }
            selected = quicklootrules::Reselect(sameList, previous, static_cast<int>(g_rowKeys.size()), static_cast<int>(keys.size()), [&](int old) {
                const auto& wanted = g_rowKeys[static_cast<std::size_t>(old)];
                const auto found = std::ranges::find_if(keys, [&](const RowKey& key) { return key.Same(wanted); });
                return found == keys.end() ? -1 : static_cast<int>(found - keys.begin());
            });
            g_rowKeys = std::move(keys);
        }

        void UpdateInventoryInterface(void* model, const RE::ObjectRefHandle* target, bool skip) {
            auto& inventory = At<RE::InventoryUserUIInterface>(model, kInterface);
            auto& selected = At<std::int32_t>(model, kSelected);
            const bool sameTarget = inventory.inventoryRef == *target;
            const auto previous = selected;
            if (!sameTarget) ResetSearch();
            const auto options = lists::Settings();
            const auto order = lists::StartOrder(lists::Scope::QuickLoot);
            std::uint64_t revision;
            {
                std::lock_guard lock(g_mutex);
                revision = g_queryRevision;
            }
            const auto signature = std::format("{}:{}:{}:{}:{}:{}:{}{}{}{}", options.enabled, options.quickLoot, options.search,
                                               static_cast<unsigned>(order.sort), order.descending, revision, options.pins.quest,
                                               options.pins.legendary, options.pins.caps, options.pins.ammo);
            if (std::exchange(g_signature, signature) != signature) inventory.entriesInvalid = true;
            // A finished render needs no rebuild: the HUD draws each row's icon from its key every frame.
            if (const auto icons = itemicons::Revision(); std::exchange(g_iconRevision, icons) != icons) {
                std::vector<Shown> shown;
                {
                    std::lock_guard lock(g_rowsMutex);
                    shown = g_shown;
                }
                for (const auto& row : shown) itemicons::Key(*row.object, row.extra.get());
            }
            arealoot::QuickLootUpdate(model, target, 0);
            pull::QuickLootUpdate(model, target, 0);
            const bool rebuilds = !skip && (inventory.entriesInvalid || !(inventory.inventoryRef == *target));
            if (rebuilds) {
                arealoot::QuickLootUpdate(model, target, 1);
                pull::QuickLootUpdate(model, target, 1);
            }
            g_update(model, target, skip);
            g_mode = At<std::int32_t>(model, kMode);
            if (!rebuilds || inventory.entriesInvalid) return;
            arealoot::QuickLootUpdate(model, target, 2);
            pull::QuickLootUpdate(model, target, 2);
            if (At<std::int32_t>(model, kMode) != kModeLoot) {
                g_rowKeys.clear();
                return;
            }
            Arrange(inventory, selected, previous, sameTarget);
            // Both windows move with the selection, so it keeps its line while rows come and go around it.
            auto& first = At<std::int32_t>(model, kFirstShown);
            if (sameTarget) {
                g_top += selected - previous;
                first += selected - previous;
            }
            // The engine never moves its first shown row to follow a selection it did not make (PopulateItemList only clamps
            // it to the list), so a moved selection would sit off the five rows with no highlight.
            first = std::clamp(first, selected - 3, std::max(selected, 0));
        }

        void TakeSelectedItem(void* model) {
            if (arealoot::QuickLootTake(model) || pull::QuickLootTake(model, false)) return;
            g_take(model);
        }

        void OnActivate(void* model) {
            // [QuickLoot] bHideCompletely: the list is gone, so activating opens the container's transfer menu. The turret
            // branch of the engine's own OnActivate does that (it clears the quick-container state, then activates the
            // reference under the crosshair, exactly as the Transfer key does); looting a selected row stays the list's.
            if (hudrules::QuickLootHidden(lists::Settings().quickLootHidden, At<std::int32_t>(model, kMode))) {
                At<std::int32_t>(model, kMode) = kModeTurret;
                g_activate(model);
                return;
            }
            if (At<std::int32_t>(model, kMode) == kModeLoot) {
                // The engine refuses to take while the looked-at container itself is empty; other corpses' rows still can.
                if (arealoot::QuickLootTake(model) || pull::QuickLootTake(model, true)) return;
            }
            g_activate(model);
        }

        itemsorter::Row Sorted(const RE::BGSInventoryItem& item, std::string name) {
            if (item.object->Is(RE::ENUM_FORM_ID::kKEYM)) name = lists::KeyName(name, RE::TESFullName::GetFullName(*item.object));
            return itemsorter::Of(item.object, name);
        }

        hudcapture::LootRow RowOf(const RE::BGSInventoryItem& item, std::uint32_t index, const RE::InventoryItemDisplayData& data,
                                  RE::TESObjectREFR* target, const lists::Options& options, std::vector<Shown>& shown) {
            const auto sorted = Sorted(item, data.itemName.c_str());
            hudcapture::LootRow row{.text = sorted.name, .count = static_cast<int>(data.itemCount), .favorite = data.isFavorite,
                                    .legendary = data.isLegendary, .tagged = data.isTaggedForSearch,
                                    .better = data.isBetterThanEquippedItem,
                                    .quest = const_cast<RE::BGSInventoryItem&>(item).IsQuestObject(index)};
            const auto* stack = StackAt(item, index);
            if (!stack) return row;
            const bool enhanced = options.enabled && options.quickLoot;
            const auto* extra = stack->extra.get();
            const FUSIONHUD_ItemSubject subject{sizeof(FUSIONHUD_ItemSubject), item.object, extra, target, target, index, 1,
                                                FUSIONHUD_LIST_QUICK_LOOT};
            const auto provided = pull::ItemRowOf(subject);
            row.components = lists::ComponentParts(item.object);
            row.locked = itemlocks::Locked(item.object, extra);
            // FO4's quick-loot rows carry no health: the condition is the one a provider decoded.
            row.condition = provided.condition.value_or(-1.0F);
            row.conditionThreshold = provided.conditionThreshold;
            const auto card = hoveritem::CardOf(*item.object, const_cast<RE::ExtraDataList*>(extra));
            row.damage = card.damage;
            row.armor = card.armor;
            row.ammo = card.ammo;
            row.ammoCount = card.ammoCount;
            if (enhanced && options.icons) {
                row.iconKey = lists::PreferredRowIcon(*item.object, sorted, provided);
                if (row.iconKey.empty()) {
                    row.iconKey = itemicons::Key(*item.object, extra);
                    shown.push_back({item.object, RE::BSTSmartPointer<RE::ExtraDataList>{const_cast<RE::ExtraDataList*>(extra)}});
                }
                row.glyph = itemsorter::GlyphOf(item.object, sorted);
            }
            if (options.favoriteNumbers) row.favoriteKey = lists::FavoriteKey(extra);
            if (options.radBadge) row.radBadge = lists::RadBadge(item.object);
            auto cardOptions = options;
            cardOptions.cardValuePerWeight = false;  // the card has its own row, [ItemHover] bValuePerWeight
            if (enhanced || cardOptions.cardDps || cardOptions.cardFormId) {
                auto hud = RE::UI::GetSingleton() ? menurefs::Get<RE::HUDMenu>() : nullptr;
                auto stats = lists::StackStats(item, index, provided.weight, hud && hud->uiMovie ? hud->uiMovie.get() : nullptr);
                for (auto& line : lists::CardExtras(cardOptions, stats, item.object, false)) row.cardRows.emplace_back(std::move(line.label), std::move(line.value));
                lists::SetCount(stats, data.itemCount);
                if (enhanced) {
                    row.weight = stats.weight;
                    row.value = stats.value;
                }
            }
            return row;
        }

        void PopulateItemList(void* model, RE::BSTSmallArray<RE::InventoryItemDisplayData, 5>& output) {
            g_populateList(model, output);
            const auto& inventory = At<RE::InventoryUserUIInterface>(model, kInterface);
            const auto options = lists::Settings();
            const auto target = inventory.inventoryRef.get();
            // The game's own five rows, for its quick container ([QuickLoot] bEnabled off), take the list's names too.
            // PopulateItemList copies entries from the final scroll offset (OG and AE).
            const auto first = At<std::int32_t>(model, kFirstShown);
            for (std::size_t i = 0; i < output.size(); ++i) {
                auto& data = output[i];
                const std::string_view label{data.itemName.c_str()};
                if (label == "$LockedContainer" || label == "...") continue;
                const auto at = first + static_cast<std::int32_t>(i);
                if (at < 0 || static_cast<std::size_t>(at) >= inventory.stackedEntries.size()) continue;
                const auto* item = ItemOf(inventory.stackedEntries[static_cast<std::size_t>(at)]);
                if (item && item->object) data.itemName = Sorted(*item, std::string{label}).name.c_str();
            }
            std::vector<hudcapture::LootRow> rows;
            std::vector<Shown> shown;
            if (output.size() == 1 && std::string_view{output[0].itemName.c_str()} == "$LockedContainer") {
                rows.push_back({.text = "$LockedContainer", .count = static_cast<int>(output[0].itemCount)});
            } else if (!inventory.entriesInvalid) {
                const auto selected = At<std::int32_t>(model, kSelected);
                const auto window = quicklootrules::Scroll(static_cast<int>(inventory.stackedEntries.size()), options.quickLootRows, selected, g_top);
                g_top = window.top;
                for (auto at = window.top; at < window.top + window.items; ++at) {
                    const auto& entry = inventory.stackedEntries[static_cast<std::size_t>(at)];
                    const auto* item = ItemOf(entry);
                    if (!item || !item->object || entry.stackIndex.empty()) continue;
                    const RE::InventoryItemDisplayData data{inventory.inventoryRef, entry};
                    rows.push_back(RowOf(*item, Indices(entry)[0], data, target.get(), options, shown));
                    rows.back().selected = at == selected;
                }
                if (window.more) rows.push_back({.text = "...", .count = 0});
            }
            std::lock_guard lock(g_rowsMutex);
            g_panel = std::move(rows);
            g_shown = std::move(shown);
        }

        bool QuickLootShown() {
            auto* ui = RE::UI::GetSingleton();
            auto hud = ui ? menurefs::Get<RE::HUDMenu>() : nullptr;
            Value widget, visible;
            return hud && hud->uiMovie && hud->uiMovie->GetVariable(&widget, "root.CenterGroup_mc.QuickContainerWidget_mc") &&
                   widget.IsDisplayObject() && widget.GetMember("visible", &visible) && visible.IsBoolean() && visible.GetBoolean();
        }
    }

    void TakeSelected(void* model) {
        if (model && g_take) g_take(model);
    }

    std::string SearchText() {
        std::lock_guard lock(g_mutex);
        return g_query;
    }

    bool Searching() { return lists::typing::Active(lists::typing::Target::QuickLoot); }

    int Mode() { return g_mode; }

    std::optional<std::vector<hudcapture::LootRow>> Rows() {
        std::lock_guard lock(g_rowsMutex);
        return g_panel;
    }

    void Install() {
        const std::array<fusionframework::hooks::Hook, 4> hooks{{
            {ids::QuickLoot::UpdateInventoryInterface, reinterpret_cast<void*>(&UpdateInventoryInterface), reinterpret_cast<void**>(&g_update)},
            {ids::QuickLoot::TakeSelectedItem, reinterpret_cast<void*>(&TakeSelectedItem), reinterpret_cast<void**>(&g_take)},
            {ids::QuickLoot::OnActivate, reinterpret_cast<void*>(&OnActivate), reinterpret_cast<void**>(&g_activate)},
            {ids::QuickLoot::PopulateItemList, reinterpret_cast<void*>(&PopulateItemList), reinterpret_cast<void**>(&g_populateList)},
        }};
        if (!fusionframework::hooks::Install(hooks, "quick loot")) return;
        lists::typing::OnShortcut(lists::typing::Target::QuickLoot, [] {
            const auto options = lists::Settings();
            if (!options.enabled || !options.quickLoot || !options.search || !QuickLootShown()) return false;
            std::string query;
            {
                std::lock_guard lock(g_mutex);
                query = g_query;
            }
            lists::typing::Start(lists::typing::Target::QuickLoot, query, [](const std::string& text, bool) {
                std::lock_guard lock(g_mutex);
                g_query = text;
                ++g_queryRevision;
            });
            return true;
        });
        spdlog::info("quick loot: order, search and row columns installed ([ItemLists])");
    }

    void BeforeLoad() {
        ResetSearch();
        g_rowKeys.clear();
        std::lock_guard lock(g_rowsMutex);
        g_panel.reset();
        g_shown.clear();
    }
}
