#include "pch.h"
#include "lists/Lists.h"
#include "lists/AreaLoot.h"
#include "lists/InventoryEntry.h"
#include "lists/ItemSorter.h"
#include "lists/Parts.h"
#include "lists/Typing.h"
#include "GameIDs.h"
#include "fusionframework/Hooks.h"
#include "fusionui/fo4/MenuRefs.h"
#include "hud/ItemIcons.h"
#include "hud/ItemTint.h"
#include "hud/HudRules.h"
#include "hud/Pull.h"

#include <RE/T/TESWeightForm.h>

#include <atomic>
#include <charconv>
#include <format>
#include <map>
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

        // HUDQuickContainerDataModel (not in CommonLibF4); offsets verified on 1.10.155 and 1.11.221.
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
        using PopulateFlash = void (*)(const RE::InventoryItemDisplayData*, Value&);
        using CountFn = std::uint32_t (*)(const RE::InventoryUserUIInterfaceEntry*);
        UpdateFn g_update{};
        ModelFn g_take{};
        ModelFn g_activate{};
        PopulateList g_populateList{};
        PopulateFlash g_populateFlash{};

        struct Identity {
            const RE::BGSInventoryItem* item{};
            std::vector<std::uint16_t> stacks;
            bool operator==(const Identity&) const = default;
        };

        std::mutex g_mutex;
        std::string g_query;
        std::uint64_t g_queryRevision{};
        std::string g_signature;

        // Row facts PopulateItemList hands to the Flash rows through a token at the end of the transient name.
        struct Row {
            std::string icon, components;
            double weight{-1}, value{-1};
            int glyph{-1};
            bool columns{}, icons{}, locked{};
            float condition{-1};
        };
        std::mutex g_rowsMutex;
        std::map<std::uint64_t, Row> g_rows;
        // The shown rows that drew their own render: asked again when a render finishes, in case a full queue dropped one.
        struct Shown {
            RE::TESBoundObject* object;
            RE::BSTSmartPointer<RE::ExtraDataList> extra;
        };
        std::vector<Shown> g_shown;
        std::uint64_t g_iconRevision{};
        std::atomic_uint64_t g_nextToken{};
        constexpr std::string_view kMarker = "\x1f" "FHQL:";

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

        std::optional<Identity> Selection(const RE::InventoryUserUIInterface& inventory, std::int32_t selected) {
            if (selected < 0 || static_cast<std::size_t>(selected) >= inventory.stackedEntries.size()) return std::nullopt;
            const auto& entry = inventory.stackedEntries[static_cast<std::size_t>(selected)];
            // Known by its item, not its handle id: the rebuild re-issues the id of a row only the entry list held, which is
            // where a fast wheel run lands (past the rows last shown), and the selection fell back to the top.
            const auto* item = ItemOf(entry);
            if (!item) return std::nullopt;
            const auto& indices = Indices(entry);
            return Identity{item, {indices.begin(), indices.end()}};
        }

        void ResetSearch() {
            std::lock_guard lock(g_mutex);
            g_query.clear();
            ++g_queryRevision;
            lists::typing::Stop(lists::typing::Target::QuickLoot);
        }

        // Search and sort over the rebuilt entries; the selection stays on the same stack. Keys stay ordinary rows: loot never
        // folds them under a keyring (a folded key left the native list, so taking everything left it behind).
        void Arrange(RE::InventoryUserUIInterface& inventory, std::int32_t& selected, const std::optional<Identity>& previous) {
            const auto options = lists::Settings();
            if (inventory.stackedEntries.empty()) return;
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
            };
            std::vector<Arranged> rows;
            auto hud = RE::UI::GetSingleton() ? menurefs::Get<RE::HUDMenu>() : nullptr;
            for (const auto& entry : Entries(inventory)) {
                const auto& native = reinterpret_cast<const RE::InventoryUserUIInterfaceEntry&>(entry);
                const auto* item = ItemOf(native);
                const auto index = entry.stackIndex.empty() ? 0u : entry.stackIndex[0];
                const char* name = item ? item->GetDisplayFullName(index) : "";
                const auto sorted = itemsorter::Of(item ? item->object : nullptr, name ? name : "");
                if (!lists::Matches(sorted.name, query)) continue;
                const bool numeric = enhanced && order.sort >= lists::Sort::Weight;
                auto stats = item && numeric ? lists::StackStats(*item, index, std::nullopt, hud && hud->uiMovie ? hud->uiMovie.get() : nullptr)
                                             : lists::Stats{};
                const auto count = Count(native);
                lists::SetCount(stats, count);
                rows.push_back({entry, lists::NameKey(sorted.name), stats, enhanced ? sorted.group : itemsorter::kNoGroup});
            }
            if (order.sort == lists::Sort::Name)
                std::stable_sort(rows.begin(), rows.end(), [&](const auto& a, const auto& b) { return order.descending ? a.name > b.name : a.name < b.name; });
            else if (order.sort != lists::Sort::Game)
                std::stable_sort(rows.begin(), rows.end(), [&](const auto& a, const auto& b) {
                    return lists::Before(lists::Key(a.stats, order.sort), lists::Key(b.stats, order.sort), order.descending);
                });
            std::ranges::stable_sort(rows, {}, &Arranged::group);
            Entries(inventory).clear();
            selected = rows.empty() ? -1 : 0;
            for (const auto& row : rows) {
                const auto index = static_cast<std::int32_t>(inventory.stackedEntries.size());
                Entries(inventory).push_back(row.entry);
                if (previous && Selection(inventory, index) == previous) selected = index;
            }
        }

        void UpdateInventoryInterface(void* model, const RE::ObjectRefHandle* target, bool skip) {
            auto& inventory = At<RE::InventoryUserUIInterface>(model, kInterface);
            auto& selected = At<std::int32_t>(model, kSelected);
            const bool sameTarget = inventory.inventoryRef == *target;
            const auto previous = sameTarget ? Selection(inventory, selected) : std::nullopt;
            if (!sameTarget) ResetSearch();
            const auto options = lists::Settings();
            const auto order = lists::StartOrder(lists::Scope::QuickLoot);
            std::uint64_t revision;
            {
                std::lock_guard lock(g_mutex);
                revision = g_queryRevision;
            }
            const auto signature = std::format("{}:{}:{}:{}:{}:{}", options.enabled, options.quickLoot, options.search,
                                               static_cast<unsigned>(order.sort), order.descending, revision);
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
            if (At<std::int32_t>(model, kMode) != kModeLoot) return;
            Arrange(inventory, selected, previous);
            // The engine never moves its first shown row to follow a selection it did not make (PopulateItemList only clamps
            // it to the list), so a moved selection would sit off the five rows with no highlight.
            auto& first = At<std::int32_t>(model, kFirstShown);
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

        // Locked: g_rowsMutex.
        Row RowOf(const RE::BGSInventoryItem& item, std::uint32_t index, std::uint32_t count, RE::TESObjectREFR* target,
                  const lists::Options& options, const itemsorter::Row& sorted) {
            Row row;
            const auto* stack = StackAt(item, index);
            if (!stack || !item.object) return row;
            const bool enhanced = options.enabled && options.quickLoot;
            const auto* extra = stack->extra.get();
            const FUSIONHUD_ItemSubject subject{sizeof(FUSIONHUD_ItemSubject), item.object, extra, target, target, index, 1,
                                                FUSIONHUD_LIST_QUICK_LOOT};
            const auto provided = pull::ItemRowOf(subject);
            row.components = lists::Components(item.object);
            row.locked = itemlocks::Locked(item.object, extra);
            row.condition = provided.condition.value_or(-1.0F);
            row.columns = enhanced;
            row.icons = enhanced && options.icons;
            if (row.icons) {
                row.icon = provided.art.empty() ? itemicons::Key(*item.object, extra) : provided.art;
                if (provided.art.empty())
                    g_shown.push_back({item.object, RE::BSTSmartPointer<RE::ExtraDataList>{const_cast<RE::ExtraDataList*>(extra)}});
                if (const auto tag = itemsorter::IconKey(sorted); provided.art.empty() && !tag.empty()) row.icon = tag;
                row.glyph = itemsorter::GlyphOf(item.object, sorted);
            }
            if (row.columns) {
                auto hud = RE::UI::GetSingleton() ? menurefs::Get<RE::HUDMenu>() : nullptr;
                auto stats = lists::StackStats(item, index, provided.weight, hud && hud->uiMovie ? hud->uiMovie.get() : nullptr);
                lists::SetCount(stats, count);
                row.weight = stats.weight;
                row.value = stats.value;
            }
            return row;
        }

        void PopulateItemList(void* model, RE::BSTSmallArray<RE::InventoryItemDisplayData, 5>& output) {
            g_populateList(model, output);
            {
                std::lock_guard lock(g_rowsMutex);
                g_shown.clear();
            }
            // PopulateItemList copies entries from the final scroll offset (OG and AE).
            const auto& inventory = At<RE::InventoryUserUIInterface>(model, kInterface);
            const auto first = At<std::int32_t>(model, kFirstShown);
            const auto options = lists::Settings();
            const auto target = inventory.inventoryRef.get();
            for (std::size_t i = 0; i < output.size(); ++i) {
                auto& data = output[i];
                const std::string_view label{data.itemName.c_str()};
                if (label == "$LockedContainer" || label == "...") continue;
                const auto at = first + static_cast<std::int32_t>(i);
                if (at < 0 || static_cast<std::size_t>(at) >= inventory.stackedEntries.size()) continue;
                const auto& entry = inventory.stackedEntries[static_cast<std::size_t>(at)];
                const auto* item = ItemOf(entry);
                if (!item || !item->object || entry.stackIndex.empty()) continue;
                std::string name{label};
                if (item->object->Is(RE::ENUM_FORM_ID::kKEYM)) name = lists::KeyName(name, RE::TESFullName::GetFullName(*item->object));
                const auto sorted = itemsorter::Of(item->object, name);
                name = sorted.name;
                const auto token = ++g_nextToken;
                {
                    std::lock_guard lock(g_rowsMutex);
                    g_rows.insert_or_assign(token, RowOf(*item, Indices(entry)[0], static_cast<std::uint32_t>(data.itemCount), target.get(), options, sorted));
                    while (g_rows.size() > 128) g_rows.erase(g_rows.begin());
                }
                data.itemName = (name + std::string(kMarker) + std::to_string(token)).c_str();
            }
        }

        void PopulateFlashData(const RE::InventoryItemDisplayData* data, Value& output) {
            std::string name{data->itemName.c_str()};
            std::optional<Row> row;
            if (const auto at = name.rfind(kMarker); at != std::string::npos) {
                std::uint64_t token{};
                const auto* start = name.data() + at + kMarker.size();
                if (const auto parsed = std::from_chars(start, name.data() + name.size(), token);
                    parsed.ec == std::errc{} && parsed.ptr == name.data() + name.size()) {
                    name.resize(at);
                    std::lock_guard lock(g_rowsMutex);
                    if (const auto found = g_rows.find(token); found != g_rows.end()) row = found->second;
                }
            }
            auto clean = *data;
            clean.itemName = name.c_str();
            g_populateFlash(&clean, output);
            // HUDQuickContainer refills five persistent row objects and FO4 writes only its own members, so ours are
            // cleared first; otherwise food inherited a weapon's CND and icon.
            for (const char* member : {"B21Condition", "B21Weight", "B21Value", "B21Columns", "B21Icons", "B21IconType", "B21IconKey",
                                       "B21Components", "B21Locked"})
                output.SetMember(member, Value{});
            if (!row) return;
            if (row->condition >= 0) output.SetMember("B21Condition", Value{row->condition});
            output.SetMember("B21Components", Value(row->components.c_str()));
            output.SetMember("B21Locked", Value(row->locked));
            output.SetMember("B21Columns", Value(row->columns));
            output.SetMember("B21Weight", Value(row->weight));
            output.SetMember("B21Value", Value(row->value));
            output.SetMember("B21Icons", Value(row->icons));
            output.SetMember("B21IconType", Value(row->glyph));
            output.SetMember("B21IconKey", Value(row->icon.c_str()));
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

    void Install() {
        const std::array<fusionframework::hooks::Hook, 5> hooks{{
            {ids::QuickLoot::UpdateInventoryInterface, reinterpret_cast<void*>(&UpdateInventoryInterface), reinterpret_cast<void**>(&g_update)},
            {ids::QuickLoot::TakeSelectedItem, reinterpret_cast<void*>(&TakeSelectedItem), reinterpret_cast<void**>(&g_take)},
            {ids::QuickLoot::OnActivate, reinterpret_cast<void*>(&OnActivate), reinterpret_cast<void**>(&g_activate)},
            {ids::QuickLoot::PopulateItemList, reinterpret_cast<void*>(&PopulateItemList), reinterpret_cast<void**>(&g_populateList)},
            {ids::QuickLoot::PopulateFlashData, reinterpret_cast<void*>(&PopulateFlashData), reinterpret_cast<void**>(&g_populateFlash)},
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
        std::lock_guard lock(g_rowsMutex);
        g_rows.clear();
        g_shown.clear();
    }
}
