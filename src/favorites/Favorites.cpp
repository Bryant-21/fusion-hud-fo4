#include "pch.h"
#include "favorites/Favorites.h"
#include "favorites/core/FavoritesRules.h"
#include "GameIDs.h"
#include "hud/Client.h"
#include "hud/ItemIcons.h"
#include "hud/ItemTint.h"
#include "lists/ItemSorter.h"
#include "hud/LeftHand.h"
#include "hud/Pull.h"
#include "hud/Settings.h"
#include "hud/UiText.h"

#include "core/MenuStyles.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "fusionui/fo4/Hud.h"
#include "fusionui/fo4/MenuRefs.h"
#include "fusionui/screens/WheelCondition.h"

#include <RE/B/BGSInventoryInterface.h>
#include <RE/I/InventoryInterface.h>

#include <atomic>
#include <chrono>
#include <format>
#include <mutex>
#include <set>

namespace fusionhud::favorites {
    namespace {
        using Value = Scaleform::GFx::Value;
        using Family = fusionui::modern::theme::Family;
        using Handle = RE::InventoryInterface::Handle;
        namespace cw = fusionui::core::wheel;
        namespace menus = fusionui::core::menus;
        namespace screens = fusionui::screens;
        namespace menurefs = fusionui::fo4::menurefs;
        constexpr auto kMenu = "FavoritesMenu";
        constexpr auto kHUDMode = "DialogueCameraMode";

        std::atomic_uint64_t generation{};  // a new open or a load: queued slot reads expire
        std::atomic_bool nativeChosen{};    // [Favorites] bEnabled, read when FavoritesMenu is created
        std::atomic_bool wheelChosen{};     // [Favorites] sLayout "wheel", read with nativeChosen
        std::atomic_bool wheelOpen{};
        std::atomic_bool mouseCursor{};     // [Favorites] bMouseCursor, read with nativeChosen
        std::atomic_bool cursorShown{};     // the free cursor is up: mouseCursor, and the mouse was used last
        RE::UI::Create_t* createMenu{};
        RE::BSTSmartPointer<RE::BSInputEnableLayer> lookLock;

        // The view model: input (main thread), Refresh (game tasks) and Draw (render thread) all take this lock.
        std::mutex modelMutex;
        screens::wheel::Model model;
        std::array<std::string, cw::kSlots> slotArt;
        std::array<FUSIONHUD_FavoritesSubject, cw::kSlots> slotSubjects{};
        float artRetry{};
        cw::Pointer pointer;
        ListSteering listSteering;
        screens::wheel::Hit pointed;  // under the free cursor
        ImVec2 cursorAt;
        bool cursorMoves{};  // cursorAt is this opening's
        auto drawnFamily = Family::Fallout76;
        std::atomic_int wheelCount{1};  // [Favorites] sWheels, read with nativeChosen
        std::vector<cw::Row> allRows;   // every favoritable row; model.rows is the quick inventory's filtered view
        std::string renameBefore;

        enum class Deferred { kNone, kInspect, kTent };
        struct Listed {
            RE::TESBoundObject* object{};
            std::uint32_t index{};
            std::uint32_t stack{};
        };
        // Opening the wheel or loading a save expires queued work; closing does not, so a deferred Inspect or Tent
        // survives the close that it requested.
        std::atomic_uint64_t epoch{};
        std::atomic<Deferred> deferred{Deferred::kNone};
        std::atomic_uint32_t deferredSlot{};
        std::atomic_bool hudHidden{};
        std::vector<Listed> listed;  // game thread only; row ids index it

        // The Fallout 4 style draws FO4's FavoritesCross: empty outer slots hide, and a hidden selection steps inward
        // (ClampSelection), so the drawn and the acted-on slot agree. Callers hold modelMutex.
        bool ListLayout() { return !model.radial && screens::wheel::UsesList(drawnFamily); }
        bool StarfieldCross() { return !model.radial && drawnFamily == Family::Starfield; }
        bool Fo4Cross() { return !model.radial && !screens::wheel::UsesList(drawnFamily) && drawnFamily != Family::Starfield; }
        void SelectOnCross(int slot) {
            const int shown = menus::Fo4CrossClamp(screens::wheel::FactsOf(model).occupied, slot);
            if (shown != model.state.selected) cw::Select(model.state, shown);
        }

        // Selects what the free cursor points at; false over nothing. Callers hold modelMutex.
        bool PickPointed() {
            auto& state = model.state;
            if (state.listOpen) {
                if (pointed.row < 0 || pointed.row >= static_cast<int>(model.rows.size())) return false;
                state.listIndex = pointed.row;
                state.listId = model.rows[static_cast<std::size_t>(pointed.row)].id;
                state.listMoved = true;
                return true;
            }
            if (pointed.slot < 0) return false;
            cw::Select(state, pointed.slot);
            return true;
        }

        bool UsingGamepad() {
            return fusionui::ActiveDevice() == fusionui::Device::Gamepad;
        }

        // Main thread. The game's own cursor: it goes with FavoritesMenu, however that closes.
        void ShowCursor(bool show) {
            if (!mouseCursor || cursorShown == show) return;
            const auto menu = menurefs::Get(kMenu);
            auto* ui = RE::UI::GetSingleton();
            if (!menu || !menu->OnStack() || !ui) return;
            cursorShown = show;
            menu->menuFlags.set(show, RE::UI_MENU_FLAGS::kUsesCursor);
            ui->RefreshCursor();
        }

        void CaptureLook(bool capture) {
            auto* manager = RE::BSInputEnableManager::GetSingleton();
            if (!manager) return;
            const auto enable = [manager](bool on) {
                for (const auto flag : {RE::UserEvents::USER_EVENT_FLAG::kLooking, RE::UserEvents::USER_EVENT_FLAG::kWheelZoom})
                    manager->EnableUserEvent(lookLock->layerID, flag, on, RE::UserEvents::SENDER_ID::kMenu);
            };
            if (!capture) {
                // Freeing a layer reports its change with no sender. FavoritesMenu's own layer still bars sneaking here, and
                // the game stands a crouched player up on any such change a menu did not send.
                if (lookLock) enable(true);
                lookLock.reset();
                return;
            }
            if (!lookLock) manager->AllocateNewLayer(lookLock, "FusionHUD_Favorites");
            if (!lookLock) {
                spdlog::warn("favorites: could not capture camera input");
                return;
            }
            enable(false);
        }

        bool CanFavorite(RE::FavoritesManager& manager, RE::TESBoundObject* object) {
            using Fn = bool (*)(RE::FavoritesManager*, const RE::TESBoundObject*);
            static REL::Relocation<Fn> canFavorite{ids::Favorites::CanFavorite};
            return object && canFavorite(&manager, object);
        }

        std::int32_t QuickkeyOf(const RE::BGSInventoryItem::Stack& stack) {
            const auto* favorite = stack.extra ? stack.extra->GetByType<RE::ExtraFavorite>() : nullptr;
            return favorite && favorite->quickkeyIndex >= 0 && favorite->quickkeyIndex < cw::kSlots ? favorite->quickkeyIndex : -1;
        }

        // Both engine entry points dereference the owner handle; pass its address explicitly.
        Handle MakeHandle(RE::PlayerCharacter& player, std::uint32_t index) {
            Handle handle{0xFFFFFFFF};
            using Construct = void (*)(Handle*, const RE::ObjectRefHandle&, std::uint32_t);
            static REL::Relocation<Construct> construct{ids::Favorites::ConstructHandle};
            construct(&handle, player.GetHandle(), index);
            return handle;
        }

        // CommonLib's empty Handle destructor does not release the engine's inventory agent.
        void Release(Handle& handle) {
            using Fn = void (*)(Handle*);
            static REL::Relocation<Fn> release{ids::Favorites::ReleaseHandle};
            release(&handle);
        }

        void ShowHUD(bool show) {
            if (hudHidden.exchange(!show) == !show) return;
            if (show) RE::SendHUDMessage::PopHUDMode(RE::HUDModeType(kHUDMode));
            else RE::SendHUDMessage::PushHUDMode(RE::HUDModeType(kHUDMode));
        }

        void SetRows(std::vector<cw::Row> rows) {
            std::scoped_lock lock(modelMutex);
            if (!wheelOpen) return;
            allRows = std::move(rows);
            model.rows = cw::Shown(allRows, model.state.category, model.state.search, model.state.sort);
            cw::RowsChanged(model.state, screens::wheel::FactsOf(model));
        }

        const char* IconKeyOf(RE::TESBoundObject* object, const RE::BGSInventoryItem::Stack* stack) {
            using GetIcon = std::uint32_t (*)(RE::TESForm*, const RE::BGSInventoryItem::Stack*);
            static REL::Relocation<GetIcon> getIcon{ids::PipboyInventoryData::GetItemIconID};
            return WheelIconKey(ItemIconName(getIcon(object, stack)));
        }

        void SendInventory(std::uint64_t token) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* inventory = player ? player->inventoryList : nullptr;
            auto* manager = RE::FavoritesManager::GetSingleton();
            if (token != epoch || !inventory || !manager) return;
            listed.clear();
            std::vector<cw::Row> rows;
            {
                RE::BSAutoReadLock lock{inventory->rwLock};
                for (std::uint32_t index = 0; index < inventory->data.size(); ++index) {
                    auto& item = inventory->data[index];
                    if (!CanFavorite(*manager, item.object)) continue;
                    std::uint32_t stackIndex{};
                    for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get(), ++stackIndex) {
                        if (!stack->count) continue;
                        const char* name = item.GetDisplayFullName(stackIndex);
                        cw::Row row{static_cast<std::uint32_t>(listed.size()), name ? name : "", static_cast<int>(stack->count),
                                    QuickkeyOf(*stack), stack->IsEquipped()};
                        row.category = cw::CategoryOf(IconKeyOf(item.object, stack));
                        row.weight = RE::TESWeightForm::GetFormWeight(item.object, item.GetInstanceData(stackIndex));
                        row.value = static_cast<int>(item.GetInventoryValue(stackIndex, false));
                        rows.push_back(std::move(row));
                        listed.push_back({item.object, index, stackIndex});
                    }
                }
            }
            if (token == epoch) SetRows(std::move(rows));
        }

        void Refresh(std::uint64_t token);

        // FavoritesManager::SetQuickkeyItem frees `slot` of its occupant first; slot -1 unassigns the stack.
        void SetQuickkey(RE::FavoritesManager& manager, const Handle& handle, std::uint32_t stack, std::int32_t slot) {
            RE::BSTArray<std::uint32_t> stacks;
            stacks.push_back(stack);
            using Set = void (*)(RE::FavoritesManager*, const Handle&, RE::BSTArray<std::uint32_t>&, std::int32_t);
            using Queue = void (*)(RE::FavoritesManager*, std::uint32_t);
            static REL::Relocation<Set> set{ids::Favorites::SetQuickkeyItem};
            static REL::Relocation<Queue> queue{ids::Favorites::QueueBufferedGeometry};
            set(&manager, handle, stacks, slot);
            if (slot >= 0) queue(&manager, static_cast<std::uint32_t>(slot));
        }

        void AssignListed(std::uint64_t token, std::uint32_t id, std::uint32_t slot) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* inventory = player ? player->inventoryList : nullptr;
            auto* manager = RE::FavoritesManager::GetSingleton();
            if (token != epoch || id >= listed.size() || slot >= cw::kSlots || !inventory || !manager) return;
            const auto entry = listed[id];
            Handle handle{0xFFFFFFFF};
            {
                RE::BSAutoReadLock lock{inventory->rwLock};
                auto* stack = entry.index < inventory->data.size() && inventory->data[entry.index].object == entry.object
                                  ? inventory->data[entry.index].stackData.get()
                                  : nullptr;
                for (auto skip = entry.stack; stack && skip; --skip) stack = stack->nextStack.get();
                if (stack && stack->count) handle = MakeHandle(*player, entry.index);
            }
            if (handle.id == 0xFFFFFFFF) {
                spdlog::info("favorites: {:08X} left the inventory before it could be assigned", entry.object->formID);
                SendInventory(token);
                return;
            }
            SetQuickkey(*manager, handle, entry.stack, static_cast<std::int32_t>(slot));
            Release(handle);
            spdlog::info("favorites: assigned {:08X} stack {} to slot {}", entry.object->formID, entry.stack, slot + 1);
            SendInventory(token);
            Refresh(generation);
        }

        // Game thread. Empties `slot`; the item stays in the inventory.
        void RemoveSlot(std::uint64_t token, std::uint32_t slot) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* inventory = player ? player->inventoryList : nullptr;
            auto* manager = RE::FavoritesManager::GetSingleton();
            if (token != epoch || slot >= cw::kSlots || !inventory || !manager) return;
            Handle handle{0xFFFFFFFF};
            std::uint32_t stackID{};
            {
                RE::BSAutoReadLock lock{inventory->rwLock};
                for (std::uint32_t index = 0; index < inventory->data.size() && handle.id == 0xFFFFFFFF; ++index) {
                    std::uint32_t stackIndex{};
                    for (auto* stack = inventory->data[index].stackData.get(); stack; stack = stack->nextStack.get(), ++stackIndex) {
                        if (!stack->count || QuickkeyOf(*stack) != static_cast<std::int32_t>(slot)) continue;
                        handle = MakeHandle(*player, index);
                        stackID = stackIndex;
                        break;
                    }
                }
            }
            if (handle.id == 0xFFFFFFFF) return;
            SetQuickkey(*manager, handle, stackID, -1);
            Release(handle);
            spdlog::info("favorites: emptied slot {}", slot + 1);
            Refresh(generation);
        }

        // Game thread. What holds `slot` now: a script can remove the stack the wheel last showed.
        std::optional<FUSIONHUD_FavoritesSubject> SlotSubject(std::uint32_t slot) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* inventory = player ? player->inventoryList : nullptr;
            if (!inventory) return std::nullopt;
            RE::BSAutoReadLock lock{inventory->rwLock};
            for (auto& item : inventory->data) {
                std::uint32_t index{};
                for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get(), ++index)
                    if (item.object && stack->count && QuickkeyOf(*stack) == static_cast<std::int32_t>(slot))
                        return FUSIONHUD_FavoritesSubject{sizeof(FUSIONHUD_FavoritesSubject), item.object, stack->extra.get(), index,
                                                          static_cast<std::int32_t>(slot)};
            }
            return std::nullopt;
        }

        // Each wheel keeps its twelve slots as base forms; the shown one lives in the engine's quickkeys.
        struct WheelSet {
            std::string name;
            std::array<std::uint32_t, cw::kSlots> forms{};
        };
        std::mutex setsMutex;  // taken after modelMutex when both are held
        std::vector<WheelSet> sets;
        int shownSet{};

        // Grows the wheels to the setting. Fewer never drops any: the hidden ones stay in the save for a larger count. Callers
        // hold setsMutex.
        void FitSets(int count) {
            const auto old = static_cast<int>(sets.size());
            if (count <= old) return;
            sets.resize(static_cast<std::size_t>(count));
            for (int i = old; i < count; ++i) {
                const int number = i + 1;
                sets[static_cast<std::size_t>(i)].name = std::vformat(fusionhud::i18n::Text("$FusionHUD_WheelN", "Wheel {}"), std::make_format_args(number));
            }
        }

        struct Live {
            std::array<std::uint32_t, cw::kSlots> forms{};  // the engine's slots now, 0 empty
            std::set<std::uint32_t> held;
        };
        Live ReadLive(RE::BGSInventoryList& inventory) {
            Live live;
            RE::BSAutoReadLock lock{inventory.rwLock};
            for (auto& item : inventory.data) {
                if (!item.object) continue;
                for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get()) {
                    if (!stack->count) continue;
                    live.held.insert(item.object->formID);
                    if (const auto q = QuickkeyOf(*stack); q >= 0) live.forms[static_cast<std::size_t>(q)] = item.object->formID;
                }
            }
            return live;
        }

        // The engine's slots into `set`; a slot whose item is no longer carried keeps it, so it comes back with the item.
        void Capture(WheelSet& set, const Live& live) {
            for (std::size_t q = 0; q < set.forms.size(); ++q)
                if (live.forms[q] || !set.forms[q] || live.held.contains(set.forms[q])) set.forms[q] = live.forms[q];
        }

        // Game thread.
        void SwitchWheel(std::uint64_t token, int target) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* inventory = player ? player->inventoryList : nullptr;
            auto* manager = RE::FavoritesManager::GetSingleton();
            if (token != epoch || !inventory || !manager) return;
            std::array<std::uint32_t, cw::kSlots> want{};
            {
                std::scoped_lock lock(setsMutex);
                if (target < 0 || target >= static_cast<int>(sets.size()) || target == shownSet) return;
                Capture(sets[static_cast<std::size_t>(shownSet)], ReadLive(*inventory));
                want = sets[static_cast<std::size_t>(target)].forms;
                shownSet = target;
            }
            using Place = std::pair<std::uint32_t, std::uint32_t>;  // item index, stack index
            for (std::int32_t q = 0; q < cw::kSlots; ++q) {
                const auto form = want[static_cast<std::size_t>(q)];
                Handle handle{0xFFFFFFFF};
                std::uint32_t stackID{};
                std::int32_t slot = q;
                {
                    RE::BSAutoReadLock lock{inventory->rwLock};
                    std::optional<Place> occupant, unassigned, any;
                    std::uint32_t occupantForm{};
                    for (std::uint32_t index = 0; index < inventory->data.size(); ++index) {
                        auto& item = inventory->data[index];
                        if (!item.object) continue;
                        std::uint32_t stackIndex{};
                        for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get(), ++stackIndex) {
                            if (!stack->count) continue;
                            const auto key = QuickkeyOf(*stack);
                            if (key == q) {
                                occupant = Place{index, stackIndex};
                                occupantForm = item.object->formID;
                            }
                            if (form && item.object->formID == form) {
                                if (key < 0 && !unassigned) unassigned = Place{index, stackIndex};
                                if (!any) any = Place{index, stackIndex};
                            }
                        }
                    }
                    if (occupant && occupantForm == form) continue;
                    // shortcut: wheels keep base forms, so an item with several stacks (modded copies) comes back as its
                    // first unassigned stack; store the stack's extra data if a specific copy has to return.
                    const auto chosen = unassigned ? unassigned : any;
                    if (chosen) {
                        handle = MakeHandle(*player, chosen->first);
                        stackID = chosen->second;
                    } else if (occupant) {
                        handle = MakeHandle(*player, occupant->first);
                        stackID = occupant->second;
                        slot = -1;
                    }
                }
                if (handle.id == 0xFFFFFFFF) continue;
                SetQuickkey(*manager, handle, stackID, slot);
                Release(handle);
            }
            spdlog::info("favorites: wheel {} shown", target + 1);
            Refresh(generation);
        }

        // The tab ring round the wheel only shows the wheels: the mouse wheel and bumpers switch them, never the pointer.
        void ResetPointer() {
            pointer = {};
        }

        // Callers hold modelMutex.
        void RequestWheel(int target) {
            if (model.state.listOpen || model.renaming || target == model.wheel || target < 0 || target >= static_cast<int>(model.wheels.size()))
                return;
            model.wheel = target;
            model.hoverTab = -1;
            RE::UIUtils::PlayMenuSound("UIMenuOK");
            const auto token = epoch.load();
            F4SE::GetTaskInterface()->AddTask([token, target] { SwitchWheel(token, target); });
        }

        void ShowInspect(std::uint32_t slot) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* inventory = player ? player->inventoryList : nullptr;
            if (!inventory || !RE::BGSInventoryInterface::GetSingleton()) return;
            Handle handle{0xFFFFFFFF};
            std::uint32_t stackID{};
            {
                RE::BSAutoReadLock lock{inventory->rwLock};
                for (std::uint32_t index = 0; index < inventory->data.size() && handle.id == 0xFFFFFFFF; ++index) {
                    std::uint32_t stackIndex{};
                    for (auto* stack = inventory->data[index].stackData.get(); stack; stack = stack->nextStack.get(), ++stackIndex) {
                        if (!stack->count || QuickkeyOf(*stack) != static_cast<std::int32_t>(slot)) continue;
                        handle = MakeHandle(*player, index);
                        stackID = stackIndex;
                        break;
                    }
                }
            }
            if (handle.id == 0xFFFFFFFF) return;
            using Show = void (*)(const RE::ObjectRefHandle&, const Handle&, std::uint32_t, bool, bool, bool);
            static REL::Relocation<Show> show{ids::Inspect::ShowInspectMenu};
            show(player->GetHandle(), handle, stackID, true, false, false);
            Release(handle);
        }

        // FavoritesMenu counts as an item menu, which blocks placement and inspection, so these commands close the
        // wheel and run once its close event has cleared that state.
        void CloseFor(Deferred command, std::uint32_t slot = 0) {
            deferredSlot = slot;
            deferred = command;
            if (auto* queue = RE::UIMessageQueue::GetSingleton()) queue->AddMessage(kMenu, RE::UI_MESSAGE_TYPE::kHide);
        }

        void ActionsClosed() {
            ShowHUD(true);
            const auto command = deferred.exchange(Deferred::kNone);
            if (command == Deferred::kNone) return;
            const auto token = epoch.load();
            const auto slot = deferredSlot.load();
            F4SE::GetTaskInterface()->AddTask([token, command, slot] {
                if (token != epoch) return;
                if (command == Deferred::kTent) pull::PlaceFavoritesTent();
                else ShowInspect(slot);
            });
        }

        using Slots = std::array<screens::wheel::Slot, cw::kSlots>;
        using Keys = std::array<std::string, cw::kSlots>;

        std::vector<screens::hud::IconRun> ArtRuns(const std::string& art) {
            if (art.empty()) return {};
            // The wheel's slots and centre are larger than a list row: its own icons come on the 128 grid.
            if (auto own = itemicons::Find(art, fusionframework::icons::kArmorIconSize); own.known) return std::move(own.runs);
            const auto icon = pull::IconFor(art);
            return icon && !icon->pending ? icon->runs : std::vector<screens::hud::IconRun>{};
        }

        screens::wheel::Thresholds slotThresholds{};

        void Publish(Slots slots, screens::wheel::Thresholds thresholds, Keys art, bool tent, const std::array<FUSIONHUD_FavoritesSubject, cw::kSlots>& subjects, std::uint64_t token) {
            std::scoped_lock lock(modelMutex);
            if (token != generation) return;
            slotSubjects = subjects;
            for (std::size_t i = 0; i < slots.size(); ++i)
                if (slots[i].runs.empty() && !art[i].empty() && art[i] == slotArt[i]) slots[i].runs = std::move(model.slots[i].runs);
            model.slots = std::move(slots);
            slotThresholds = thresholds;
            slotArt = std::move(art);
            model.tent = tent;
        }

        // The slots FavoritesMenu's favInfoArray would show, read straight from the inventory.
        void Refresh(std::uint64_t token) {
            if (token != generation) return;
            Slots slots;
            screens::wheel::Thresholds thresholds{};
            Keys art;
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* inventory = player ? player->inventoryList : nullptr;
            if (!inventory) return;
            std::array<FUSIONHUD_FavoritesSubject, cw::kSlots> subjects{};
            std::array<const RE::TESAmmo*, cw::kSlots> ammo{};
            {
                RE::BSAutoReadLock lock{inventory->rwLock};
                for (auto& item : inventory->data) {
                    if (!item.object) continue;
                    std::uint32_t index{};
                    for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get(), ++index) {
                        const auto q = QuickkeyOf(*stack);
                        if (q < 0 || !stack->count) continue;
                        const auto i = static_cast<std::size_t>(q);
                        auto& slot = slots[i];
                        const char* name = item.GetDisplayFullName(index);
                        const auto sorted = itemsorter::Of(item.object, name && *name ? name : RE::TESFullName::GetFullName(*item.object));
                        slot.name = sorted.name;
                        if (slot.name.empty()) slot.name = "?";
                        slot.count = static_cast<int>(stack->count);
                        slot.icon = itemsorter::IconKey(item.object, sorted);
                        if (slot.icon.empty()) slot.icon = IconKeyOf(item.object, stack);
                        slot.tint = itemtint::Colored() ? itemtint::OfGlyph(itemsorter::GlyphOf(item.object, sorted)) : 0;
                        slot.equipped = stack->IsEquipped();
                        slot.leftHand = fusionhud::InLeftHand(item.object, *stack);
                        subjects[i] = {sizeof(FUSIONHUD_FavoritesSubject), item.object, stack->extra.get(), index, q};
                        if (auto* weapon = item.object->As<RE::TESObjectWEAP>()) {
                            const auto* data = static_cast<const RE::TESObjectWEAP::InstanceData*>(item.GetInstanceData(index));
                            ammo[i] = data ? data->ammo : weapon->weaponData.ammo;
                        }
                    }
                }
                for (auto& item : inventory->data)
                    for (std::size_t i = 0; i < ammo.size(); ++i) {
                        if (!ammo[i] || item.object != ammo[i]) continue;
                        for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get())
                            slots[i].ammoCount += static_cast<int>(stack->count);
                    }
            }
            // Outside the lock: providers read the inventory themselves.
            for (std::size_t i = 0; i < subjects.size(); ++i) {
                if (!subjects[i].object) continue;
                auto extra = pull::FavoritesSlotOf(subjects[i]);
                thresholds[i] = extra.conditionThreshold;
                if (extra.condition) slots[i].condition = *extra.condition;
                slots[i].toLeftHand = extra.toLeftHand;
                art[i] = std::move(extra.art);
                if (art[i].empty())
                    art[i] = itemicons::Key(*static_cast<RE::TESBoundObject*>(const_cast<void*>(subjects[i].object)),
                                            static_cast<const RE::ExtraDataList*>(subjects[i].extra));
            }
            for (std::size_t i = 0; i < ammo.size(); ++i) {
                if (ammo[i]) slots[i].ammo = itemsorter::Of(nullptr, RE::TESFullName::GetFullName(*ammo[i])).name;
                slots[i].runs = ArtRuns(art[i]);
            }
            Publish(std::move(slots), thresholds, std::move(art), pull::FavoritesTent(), subjects, token);
        }

        void QueueRefresh() {
            const auto token = generation.load();
            F4SE::GetTaskInterface()->AddTask([token] { Refresh(token); });
        }

        void UseSlot(int slot) {
            const auto menu = menurefs::Get(kMenu);
            Value code;
            if (!wheelOpen || !menu || !menu->OnStack() || !menu->menuObj.IsObject() || !menu->menuObj.GetMember("BGSCodeObj", &code) ||
                !code.IsObject()) {
                spdlog::warn("favorites: stock code object missing; slot {} not used", slot + 1);
                return;
            }
            // The native FavoritesMenu callback accepts GFx UInt, not Int.
            Value index(static_cast<std::uint32_t>(slot));
            if (!code.Invoke("useQuickkey", nullptr, &index, 1)) spdlog::warn("favorites: useQuickkey rejected slot {}", slot + 1);
        }

        void Execute(const cw::Intent& intent) {
            using enum cw::IntentKind;
            switch (intent.kind) {
            case None: break;
            case Use: UseSlot(intent.slot); break;
            case Close:
                if (auto* queue = RE::UIMessageQueue::GetSingleton()) queue->AddMessage(kMenu, RE::UI_MESSAGE_TYPE::kHide);
                break;
            case OpenList: {
                RE::UIUtils::PlayMenuSound("UIMenuOK");
                const auto token = epoch.load();
                F4SE::GetTaskInterface()->AddTask([token] { SendInventory(token); });
                break;
            }
            case CloseList: RE::UIUtils::PlayMenuSound("UIMenuCancel"); break;
            case Assign: {
                RE::UIUtils::PlayMenuSound("UIMenuOK");
                const auto token = epoch.load();
                const auto id = intent.row;
                const auto slot = static_cast<std::uint32_t>(intent.slot);
                F4SE::GetTaskInterface()->AddTask([token, id, slot] { AssignListed(token, id, slot); });
                break;
            }
            case Remove: {
                RE::UIUtils::PlayMenuSound("UIMenuCancel");
                const auto token = epoch.load();
                const auto slot = static_cast<std::uint32_t>(intent.slot);
                F4SE::GetTaskInterface()->AddTask([token, slot] { RemoveSlot(token, slot); });
                break;
            }
            case Inspect:
                if (intent.slot >= 0 && intent.slot < cw::kSlots) CloseFor(Deferred::kInspect, static_cast<std::uint32_t>(intent.slot));
                break;
            case Tent:
                if (pull::FavoritesTent()) CloseFor(Deferred::kTent);
                break;
            case LeftHand: {
                if (intent.slot < 0 || intent.slot >= cw::kSlots) break;
                const void* shown;
                {
                    std::scoped_lock lock(modelMutex);
                    shown = slotSubjects[static_cast<std::size_t>(intent.slot)].object;
                }
                if (!shown) break;
                RE::UIUtils::PlayMenuSound("UIMenuOK");
                F4SE::GetTaskInterface()->AddTask([slot = static_cast<std::uint32_t>(intent.slot), shown] {
                    if (const auto subject = SlotSubject(slot); subject && subject->object == shown) pull::FavoritesAction(*subject, "leftHand");
                    QueueRefresh();
                });
                break;
            }
            }
        }

        bool ListOpen() {
            std::scoped_lock lock(modelMutex);
            return model.state.listOpen;
        }

        bool CrossNavigation() {
            std::scoped_lock lock(modelMutex);
            return StarfieldCross() || Fo4Cross();
        }

        ExtraButton ReadExtra(WheelDevice device, std::uint32_t code, bool pressed) {
            std::scoped_lock lock(modelMutex);
            return ReadExtraButton(device, code, pressed, model.state.listOpen, model.wheels.size() > 1, model.renaming);
        }

        void Input(std::string_view action);

        void OnExtra(Extra action) {
            if (action == Extra::Change) return Input("Change");
            std::scoped_lock lock(modelMutex);
            if (!wheelOpen) return;
            auto& state = model.state;
            const int wheels = static_cast<int>(model.wheels.size());
            const bool named = model.wheel >= 0 && model.wheel < wheels;
            switch (action) {
            case Extra::PrevWheel:
            case Extra::NextWheel: RequestWheel(cw::StepWheel(model.wheel, action == Extra::NextWheel ? 1 : -1, wheels)); break;
            case Extra::Rename:
                if (!named) break;
                renameBefore = model.wheels[static_cast<std::size_t>(model.wheel)];
                model.renaming = true;
                break;
            case Extra::Finish:
            case Extra::Abort: {
                if (!named) break;
                auto& name = model.wheels[static_cast<std::size_t>(model.wheel)];
                if (action == Extra::Abort || name.find_first_not_of(' ') == std::string::npos) name = renameBefore;
                model.renaming = false;
                std::scoped_lock setsLock(setsMutex);
                if (model.wheel < static_cast<int>(sets.size())) sets[static_cast<std::size_t>(model.wheel)].name = name;
                break;
            }
            case Extra::Erase:
                if (model.renaming && named) EraseText(model.wheels[static_cast<std::size_t>(model.wheel)]);
                else if (state.listOpen) {
                    EraseText(state.search);
                    cw::Refilter(state, allRows, model.rows);
                }
                break;
            case Extra::PrevCategory:
            case Extra::NextCategory:
                state.category = static_cast<cw::Category>(
                    cw::StepWheel(static_cast<int>(state.category), action == Extra::NextCategory ? 1 : -1, cw::kCategories));
                cw::Refilter(state, allRows, model.rows);
                break;
            case Extra::Sort:
                state.sort = static_cast<cw::Sort>((static_cast<int>(state.sort) + 1) % cw::kSorts);
                cw::Refilter(state, allRows, model.rows);
                break;
            default: break;
            }
        }

        bool Typed(std::uint32_t ch) {
            std::scoped_lock lock(modelMutex);
            if (!wheelOpen) return false;
            if (model.renaming && model.wheel >= 0 && model.wheel < static_cast<int>(model.wheels.size())) {
                AppendText(model.wheels[static_cast<std::size_t>(model.wheel)], ch, kWheelNameBytes);
                return true;
            }
            if (!model.state.listOpen) return false;
            // Space is the list's Accept.
            if (ch != ' ') {
                AppendText(model.state.search, ch, 40);
                cw::Refilter(model.state, allRows, model.rows);
            }
            return true;
        }

        void Input(std::string_view action) {
            const auto command = CommandFor(action);
            if (!command) return;
            cw::Intent intent;
            {
                std::scoped_lock lock(modelMutex);
                if (!wheelOpen) return;
                const int dx = action == "Left" ? -1 : action == "Right" ? 1 : 0;
                const int dy = action == "Up" ? -1 : action == "Down" ? 1 : 0;
                if (StarfieldCross() && !model.state.listOpen && (dx || dy)) {
                    cw::Select(model.state, menus::StarfieldCrossStep(model.state.selected, dx, dy));
                    return;
                }
                if (Fo4Cross() && !model.state.listOpen) {
                    const auto occupied = screens::wheel::FactsOf(model).occupied;
                    if (dx || dy) {
                        SelectOnCross(menus::Fo4CrossStep(occupied, model.state.selected, dx, dy));
                        return;
                    }
                    SelectOnCross(model.state.selected);
                }
                intent = cw::Step(model.state, *command, screens::wheel::FactsOf(model));
            }
            Execute(intent);
        }

        void Click() {
            if (cursorShown) {
                std::scoped_lock lock(modelMutex);
                if (!PickPointed()) return;
            }
            Input("Click");
        }

        // Right stick, screen axes (y down).
        void PointAt(float x, float y) {
            std::scoped_lock lock(modelMutex);
            if (!wheelOpen) return;
            if (ListLayout()) {
                const auto now = static_cast<std::uint64_t>(
                    std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
                if (const int step = listSteering.Stick(y, now))
                    cw::Step(model.state, step > 0 ? cw::Command::Next : cw::Command::Previous, screens::wheel::FactsOf(model));
            } else if (StarfieldCross()) {
                if (const int slot = menus::StarfieldCrossSlot(x, y); slot >= 0) cw::Select(model.state, slot);
            } else if (Fo4Cross()) {
                if (const int slot = menus::Fo4CrossSlot(screens::wheel::FactsOf(model).occupied, x, y); slot >= 0) SelectOnCross(slot);
            } else if (x * x + y * y >= 0.0625F) {
                cw::Select(model.state, cw::Sector(x, y));
            }
        }

        void MoveMouse(float dx, float dy) {
            std::scoped_lock lock(modelMutex);
            if (!wheelOpen || cursorShown) return;
            if (ListLayout()) {
                int steps = listSteering.Mouse(dy);
                const auto command = steps > 0 ? cw::Command::Next : cw::Command::Previous;
                for (; steps != 0; steps += steps > 0 ? -1 : 1) cw::Step(model.state, command, screens::wheel::FactsOf(model));
                return;
            }
            if (model.state.listOpen) return;
            const int radial = pointer.Move(dx, dy);
            if (Fo4Cross()) {
                if (const int slot = menus::Fo4CrossSlot(screens::wheel::FactsOf(model).occupied, pointer.x / 240, pointer.y / 240); slot >= 0)
                    SelectOnCross(slot);
                return;
            }
            const int slot = StarfieldCross() ? menus::StarfieldCrossSlot(pointer.x / 240, pointer.y / 240) : radial;
            if (slot >= 0) cw::Select(model.state, slot);
        }

        WheelDevice DeviceOf(const RE::InputEvent& event) {
            return event.device == RE::INPUT_DEVICE::kKeyboard ? WheelDevice::kKeyboard
                   : event.device == RE::INPUT_DEVICE::kMouse  ? WheelDevice::kMouse
                   : event.device == RE::INPUT_DEVICE::kGamepad ? WheelDevice::kGamepad
                                                                : WheelDevice::kOther;
        }

        // The native wheel draws over the hidden stock FavoritesMenu, so every wheel input is taken here and stopped
        // before the stock movie can act on its own selection.
        void Route(const RE::InputEvent& event) {
            const auto stop = [&] { const_cast<RE::InputEvent&>(event).handled = RE::InputEvent::HANDLED_RESULT::kStop; };
            const auto* moved = event.As<RE::ThumbstickEvent>();
            if (moved ? std::hypot(moved->xValue, moved->yValue) >= 0.25F : event.device == RE::INPUT_DEVICE::kGamepad) ShowCursor(false);
            if (const auto* typed = event.As<RE::CharacterEvent>()) {
                if (Typed(typed->charCode)) stop();
                return;
            }
            if (const auto* button = event.As<RE::ButtonEvent>()) {
                const auto device = DeviceOf(event);
                if (const auto extra = ReadExtra(device, button->idCode, button->QJustPressed()); extra.consume) {
                    stop();
                    if (extra.action != Extra::None) OnExtra(extra.action);
                    return;
                }
                auto routed = ReadWheelButton(device, button->idCode, button->QJustPressed(), button->QReleased());
                if (!routed.consume)
                    routed = ReadWheelEvent(device, button->idCode, button->QUserEvent().c_str(), button->QJustPressed(), button->QReleased(),
                                            ListOpen(), CrossNavigation());
                if (!routed.consume) return;
                stop();
                if (routed.action) routed.action == std::string_view("Click") ? Click() : Input(routed.action);
            } else if (const auto* mouse = event.As<RE::MouseMoveEvent>()) {
                if (!UsingGamepad()) ShowCursor(true);
                MoveMouse(static_cast<float>(mouse->mouseInputX), static_cast<float>(mouse->mouseInputY));
                stop();
            } else if (const auto* stick = event.As<RE::ThumbstickEvent>(); stick && stick->idCode == RE::ThumbstickEvent::kRight) {
                PointAt(stick->xValue, -stick->yValue);
                stop();
            }
        }

        using InputFn = void (*)(RE::MenuControls*, const RE::InputEvent*);
        using CursorStickFn = void (*)(RE::BSInputEventUser*, const RE::ThumbstickEvent*);
        InputFn originalInput{};
        CursorStickFn originalCursorStick{};

        // FO4 opens the pause menu over the wheel when the window loses focus; FusionUI hides the wheel there, and the
        // pause menu takes the input until it closes.
        bool WheelTakesInput() { return wheelOpen && !menurefs::IsOpen<RE::PauseMenu>(); }

        void HandleInput(RE::MenuControls* receiver, const RE::InputEvent* head) {
            if (WheelTakesInput())
                for (auto* event = head; event; event = event->next)
                    if (event->handled != RE::InputEvent::HANDLED_RESULT::kStop) Route(*event);
            originalInput(receiver, head);
        }

        // MenuCursor is a separate input receiver; consuming MenuControls' copy alone cannot keep it from turning the
        // same stick movement into cursor hover.
        void HandleCursorStick(RE::BSInputEventUser* cursor, const RE::ThumbstickEvent* event) {
            if (!WheelTakesInput()) originalCursorStick(cursor, event);
        }

        // The stock menu stays the input and lifecycle host behind the native wheel: its movie is hidden, it takes no
        // cursor unless [Favorites] bMouseCursor gives it one, and movement keeps reaching the player.
        RE::IMenu* CreateMenu(const RE::UIMessage& message) {
            const auto ini = settings::Effective();
            nativeChosen = ini->GetBool("Favorites", "bEnabled", true);
            wheelChosen = ini->GetString("Favorites", "sLayout", "wheel") == "wheel";
            wheelCount = WheelCount(ini->GetString("Favorites", "sWheels", "4"));
            mouseCursor = nativeChosen && ini->GetBool("Favorites", "bMouseCursor", false);
            cursorShown = mouseCursor && !UsingGamepad();
            auto* menu = createMenu(message);
            if (menu && nativeChosen) {
                if (ini->GetBool("Favorites", "bPause", true)) menu->menuFlags.set(RE::UI_MENU_FLAGS::kPausesGame);
                menu->menuFlags.set(RE::UI_MENU_FLAGS::kUsesMenuContext, RE::UI_MENU_FLAGS::kModal);
                menu->menuFlags.reset(RE::UI_MENU_FLAGS::kUsesMovementToDirection);
                menu->menuFlags.set(cursorShown.load(), RE::UI_MENU_FLAGS::kUsesCursor);
                if (mouseCursor) {
                    // FavoritesMenu would hand the cursor to its own renderer, off the screen.
                    menu->menuFlags.reset(RE::UI_MENU_FLAGS::kAssignCursorToRenderer);
                    // The hidden stock cross takes no hover.
                    if (menu->menuObj.IsObject()) {
                        menu->menuObj.SetMember("mouseEnabled", Value(false));
                        menu->menuObj.SetMember("mouseChildren", Value(false));
                    }
                }
                if (menu->uiMovie) menu->uiMovie->SetVisible(false);
            }
            return menu;
        }

        // Overlay, not modal: with [Favorites] bPause off the world keeps running and the player keeps moving while
        // the wheel is open, and the stock menu's input layer already routes every wheel key here.
        class Overlay final : public Client {
        public:
            void OnContextCreated(const fusionui::FrameContext& context) override {
                fusionui::fo4::InitContext();
                fusionui::icons::Load(context.d3d);
            }

            void Draw(const fusionui::FrameContext& context) override {
                std::scoped_lock lock(modelMutex);
                if (!wheelOpen) return;
                const auto family = fusionui::modern::theme::CurrentAppearance().family;
                if (family != drawnFamily) {
                    drawnFamily = family;
                    listSteering = {};
                    ResetPointer();
                }
                fusionui::icons::Load(context.d3d);
                // Rendered art can still be on its way from the provider.
                if ((artRetry += context.deltaSeconds) >= 0.25F) {
                    artRetry = 0;
                    for (std::size_t i = 0; i < slotArt.size(); ++i)
                        if (model.slots[i].runs.empty() && !slotArt[i].empty()) model.slots[i].runs = ArtRuns(slotArt[i]);
                }
                if (Fo4Cross()) SelectOnCross(model.state.selected);  // slots refreshed since the last frame may hide it
                cw::Advance(model.state, context.deltaSeconds);
                fusionui::fo4::hud::Begin("##fusionhud-favorites", fusionui::fo4::kFo76Stage);
                model.pointer = cursorShown;
                screens::wheel::Draw(model, 1.0F, slotThresholds);
                if (cursorShown) {
                    const ImVec2 at{context.cursorX, context.cursorY};
                    pointed = screens::wheel::Pointed();
                    // A resting cursor leaves the selection to the keys and the mouse wheel.
                    if (cursorMoves && (at.x != cursorAt.x || at.y != cursorAt.y)) PickPointed();
                    cursorAt = at;
                    cursorMoves = true;
                } else {
                    cursorMoves = false;
                }
                fusionui::fo4::hud::End();
            }
        };
        Overlay overlay;

        class Watch : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                if (event.menuName != kMenu) return RE::BSEventNotifyControl::kContinue;
                ++generation;
                const bool open = event.opening && nativeChosen;
                bool backToFirst = false;
                {
                    std::scoped_lock lock(modelMutex);
                    wheelOpen = open;
                    if (open) {
                        // The last highlighted slot stays; the list, fades and roll-on start over. The quick
                        // inventory keeps its category and sort; the search starts empty.
                        const int selected = model.state.selected;
                        const auto category = model.state.category;
                        const auto sort = model.state.sort;
                        model.state = {};
                        model.state.category = category;
                        model.state.sort = sort;
                        cw::Select(model.state, selected);
                        model.state.ages.fill(10.0F);
                        model.rows.clear();
                        allRows.clear();
                        model.renaming = false;
                        model.hoverTab = -1;
                        model.wheels.clear();
                        model.radial = wheelChosen;
                        if (const int count = wheelCount.load(); model.radial) {
                            std::scoped_lock setsLock(setsMutex);
                            FitSets(count);
                            for (int i = 0; i < count; ++i) model.wheels.push_back(sets[static_cast<std::size_t>(i)].name);
                            // A wheel the setting now hides gives way to the first, which brings its own slots back.
                            backToFirst = shownSet >= count;
                            model.wheel = backToFirst ? 0 : shownSet;
                        }
                        ResetPointer();
                        listSteering = {};
                        pointed = {};
                        cursorMoves = false;
                    }
                }
                CaptureLook(open);
                if (open) {
                    if (auto* cursor = RE::MenuCursor::GetSingleton(); cursor && cursorShown) cursor->CenterCursor();
                    ++epoch;
                    if (backToFirst) {
                        const auto token = epoch.load();
                        F4SE::GetTaskInterface()->AddTask([token] { SwitchWheel(token, 0); });
                    }
                    deferred = Deferred::kNone;
                    ShowHUD(false);
                    fusionui::Open(overlay);
                    QueueRefresh();
                } else if (!event.opening) {
                    fusionui::Close(overlay);
                    ActionsClosed();
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        Watch watch;
    }

    void Install() {
        static bool installed{};
        if (installed) return;
        auto* controls = RE::MenuControls::GetSingleton();
        auto* cursor = RE::MenuCursor::GetSingleton();
        auto* ui = RE::UI::GetSingleton();
        if (!controls || !cursor || !ui) return;
        {
            RE::BSAutoWriteLock lock{RE::UI::GetMenuMapRWLock()};
            const auto entry = ui->menuMap.find(kMenu);
            if (entry == ui->menuMap.end() || !entry->second.create) {
                spdlog::warn("favorites: native menu factory unavailable");
                return;
            }
            createMenu = entry->second.create;
            entry->second.create = &CreateMenu;
        }
        auto* cursorUser = static_cast<RE::BSInputEventUser*>(cursor);
        REL::Relocation<std::uintptr_t> cursorTable{*reinterpret_cast<std::uintptr_t*>(cursorUser)};
        ArmAndWrite(cursorTable, 0x4, originalCursorStick, &HandleCursorStick);
        REL::Relocation<std::uintptr_t> inputTable{*reinterpret_cast<std::uintptr_t*>(controls)};
        ArmAndWrite(inputTable, 0x0, originalInput, &HandleInput);
        ui->GetEventSource<RE::MenuOpenCloseEvent>()->RegisterSink(&watch);
        fusionui::Register(overlay, {.name = "FusionHUDFavorites", .modal = false});
        installed = true;
        spdlog::info("favorites: native wheel / cross over the stock FavoritesMenu ([Favorites] bEnabled)");
    }

    void SaveWheels(const F4SE::SerializationInterface* serial) {
        std::vector<WheelSet> copy;
        std::uint32_t shown{};
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* inventory = player ? player->inventoryList : nullptr;
            std::scoped_lock lock(setsMutex);
            if (sets.size() < 2) return;
            if (inventory) Capture(sets[static_cast<std::size_t>(shownSet)], ReadLive(*inventory));
            copy = sets;
            shown = static_cast<std::uint32_t>(shownSet);
        }
        const auto count = static_cast<std::uint32_t>(copy.size());
        bool ok = serial->OpenRecord(kWheelsRecord, kWheelsVersion) && serial->WriteRecordData(&count, sizeof(count)) &&
                  serial->WriteRecordData(&shown, sizeof(shown));
        for (const auto& set : copy) {
            const auto length = static_cast<std::uint32_t>(set.name.size());
            ok = ok && serial->WriteRecordData(&length, sizeof(length)) && (!length || serial->WriteRecordData(set.name.data(), length)) &&
                 serial->WriteRecordData(set.forms.data(), static_cast<std::uint32_t>(sizeof(set.forms)));
        }
        if (!ok) spdlog::error("favorites: could not save the wheels");
    }

    void LoadWheels(const F4SE::SerializationInterface* serial, std::uint32_t version, std::uint32_t length) {
        const auto read = [&](void* data, std::uint32_t size) { return size <= length && serial->ReadRecordData(data, size) == size && ((length -= size), true); };
        std::uint32_t count{}, shown{};
        if (version != kWheelsVersion || !read(&count, sizeof(count)) || !read(&shown, sizeof(shown)) || count > 64 || shown >= count) {
            spdlog::error("favorites: invalid wheels record; the wheels start over");
            return;
        }
        std::vector<WheelSet> loaded(count);
        for (auto& set : loaded) {
            std::uint32_t size{};
            if (!read(&size, sizeof(size)) || size > 256) return spdlog::error("favorites: truncated wheels record; the wheels start over");
            set.name.resize(size);
            if ((size && !read(set.name.data(), size)) || !read(set.forms.data(), static_cast<std::uint32_t>(sizeof(set.forms))))
                return spdlog::error("favorites: truncated wheels record; the wheels start over");
            for (auto& form : set.forms)
                if (form) form = serial->ResolveFormID(form).value_or(0);
        }
        std::scoped_lock lock(setsMutex);
        sets = std::move(loaded);
        shownSet = static_cast<int>(shown);
    }

    void RevertWheels() {
        std::scoped_lock lock(setsMutex);
        sets.clear();
        shownSet = 0;
    }

    void BeforeLoad() {
        ++generation;
        ++epoch;
        deferred = Deferred::kNone;
        wheelOpen = false;
        fusionui::Close(overlay);
        CaptureLook(false);
        ShowHUD(true);
    }
}
