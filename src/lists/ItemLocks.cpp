#include "pch.h"
#include "lists/Lists.h"
#include "lists/Parts.h"
#include "lists/Typing.h"
#include "GameIDs.h"
#include "fusionframework/Hooks.h"
#include "fusionui/fo4/MenuRefs.h"
#include "hud/InputHandlers.h"
#include "hud/Settings.h"
#include "hud/UiText.h"
#include "fusionui/Keybindings.h"

#include <RE/E/ExtraUniqueID.h>

#include <atomic>
#include <mutex>
#include <span>

// The lock key is the stack's ExtraUniqueID, written on first lock.
namespace fusionhud::itemlocks {
    namespace {
        using StackData = RE::BGSInventoryItem::Stack;
        namespace menurefs = fusionui::fo4::menurefs;
        // TESObjectREFR::RemoveItem returns ObjectRefHandle from a member function: MSVC passes the result slot after
        // `this`, so the detour takes it explicitly.
        using Remove = RE::ObjectRefHandle* (*)(RE::TESObjectREFR*, RE::ObjectRefHandle*, RE::TESObjectREFR::RemoveItemData&);
        using RemoveAll = void (*)(RE::TESObjectREFR*, RE::TESObjectREFR*, RE::ITEM_REMOVE_REASON);
        using Transfer = void (*)(RE::BarterMenu*, std::uint32_t, std::uint32_t, bool);
        Remove g_remove{};
        RemoveAll g_removeAll{};
        Transfer g_transfer{};
        bool g_installed{};
        std::mutex g_mutex;
        Locks g_locks;

        Key Identity(const RE::TESBoundObject* object, const RE::ExtraDataList* extra) {
            const auto* uid = extra ? extra->GetByType<RE::ExtraUniqueID>() : nullptr;
            return uid && object ? Key{uid->baseID, object->formID, uid->uniqueID} : Key{};
        }

        void Notice(const char* key, const char* english) {
            const auto text = lists::Text(key, english);
            RE::SendHUDMessage::ShowHUDMessage(text.c_str(), nullptr, true, false);
        }
        void LockedNotice() { Notice("$FusionHUD_ItemLocked", "Item locked"); }

        bool Enabled() { return settings::Effective()->GetBool("ItemLists", "bItemLocks", true); }

        constexpr const char* kProvider = "FusionHUD";
        constexpr const char* kKeyID = "lockItemKey";

        int HeldModifiers() {
            const auto held = [](int vk) { return (::GetAsyncKeyState(vk) & 0x8000) != 0; };
            return (held(VK_SHIFT) ? 1 : 0) | (held(VK_CONTROL) ? 2 : 0) | (held(VK_MENU) ? 4 : 0);
        }

        bool Modal() {
            return !RE::UI::GetSingleton() || menurefs::IsOpen<RE::Console>() || menurefs::IsOpen<RE::PauseMenu>() ||
                   menurefs::IsOpen<RE::MessageBoxMenu>() || menurefs::IsOpen<RE::ExamineConfirmMenu>();
        }

        const StackData* StackAt(const RE::BGSInventoryItem& item, std::uint32_t index) {
            const auto* stack = item.stackData.get();
            for (; stack && index; --index) stack = stack->nextStack.get();
            return stack;
        }

        void Refresh(RE::TESBoundObject* object) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* manager = RE::PipboyDataManager::GetSingleton();
            if (player && player->inventoryList && manager && manager->inventoryData.inventoryObject) {
                std::optional<RE::BGSInventoryItem> copy;
                {
                    RE::BSAutoReadLock lock{player->inventoryList->rwLock};
                    for (const auto& item : player->inventoryList->data)
                        if (item.object == object) {
                            copy = item;
                            break;
                        }
                }
                if (copy) {
                    using Rebuild = void (*)(RE::PipboyInventoryData*, const RE::BGSInventoryItem*);
                    static REL::Relocation<Rebuild> rebuild{ids::ItemLocks::RepopulateItem};
                    auto& inventory = manager->inventoryData;
                    inventory.LockDataGroup();
                    rebuild(&inventory, &*copy);
                    inventory.UnlockDataGroup();
                }
            }
            pipboylist::Touch();
            F4SE::GetTaskInterface()->AddUITask([] {
                if (!RE::UI::GetSingleton()) return;
                if (auto menu = menurefs::Get<RE::ExamineMenu>(); menu && menu->OnStack())
                    menu->UpdateItemList(static_cast<std::int32_t>(menu->GetSelectedIndex()));
            });
        }

        class Match : public RE::BGSInventoryItem::StackDataCompareFunctor {
        public:
            Match(const StackData* stack, std::uint32_t count) : stack_(stack), count_(count) {}
            bool CompareData(const StackData& stack) override { return &stack == stack_ && stack.count == count_; }

        private:
            const StackData* stack_;
            std::uint32_t count_;
        };
        class WriteUID : public RE::BGSInventoryItem::StackDataWriteFunctor {
        public:
            WriteUID(std::uint16_t uid, std::uint32_t owner) : uid_(uid), owner_(owner) { shouldSplitStacks = false; }
            void WriteDataImpl(RE::TESBoundObject& object, StackData& stack) override {
                if (!stack.extra) stack.extra.reset(new RE::ExtraDataList());
                using Set = void (*)(RE::ExtraDataList*, std::uint16_t, std::uint32_t);
                static REL::Relocation<Set> set{RE::ID::ExtraDataList::SetUniqueID};
                set(stack.extra.get(), uid_, owner_);
                key = Identity(&object, stack.extra.get());
            }
            Key key;

        private:
            std::uint16_t uid_;
            std::uint32_t owner_;
        };

        bool HasLockedStacks(RE::TESObjectREFR& owner, RE::TESBoundObject* object, std::span<const std::uint32_t> indices) {
            if (!owner.inventoryList) return false;
            // Every item the player loses comes through here, and most saves lock nothing.
            if (std::lock_guard lock(g_mutex); g_locks.keys.empty()) return false;
            if (!Enabled()) return false;
            RE::BSAutoReadLock read{owner.inventoryList->rwLock};
            for (const auto& item : owner.inventoryList->data) {
                if (object && item.object != object) continue;
                std::uint32_t index{};
                for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get(), ++index)
                    if (stack->count && (indices.empty() || std::ranges::find(indices, index) != indices.end()) &&
                        Locked(item.object, stack->extra.get()))
                        return true;
            }
            return false;
        }

        // Scrapping is refused before the bench credits the components (WorkbenchScrap), and selling before the barter offer.
        bool Refused(RE::ITEM_REMOVE_REASON reason) {
            return Refuses(static_cast<RemoveReason>(std::to_underlying(reason)), menurefs::IsOpen<RE::ContainerMenu>());
        }

        RE::ObjectRefHandle* RemoveItem(RE::TESObjectREFR* owner, RE::ObjectRefHandle* result, RE::TESObjectREFR::RemoveItemData& remove) {
            if (remove.object && Refused(remove.reason) && HasLockedStacks(*owner, remove.object, {remove.stackData.data(), remove.stackData.size()})) {
                LockedNotice();
                *result = {};
                return result;
            }
            return g_remove(owner, result, remove);
        }

        void RemoveAllItems(RE::TESObjectREFR* owner, RE::TESObjectREFR* destination, RE::ITEM_REMOVE_REASON reason) {
            // Stock RemoveAllItems hands its reason to RemoveItem and retries an unchanged row forever when that refuses it.
            if (owner && owner == RE::PlayerCharacter::GetSingleton() && Refused(reason) && HasLockedStacks(*owner, nullptr, {})) {
                LockedNotice();
                return;
            }
            g_removeAll(owner, destination, reason);
        }

        void TransferBarterItem(RE::BarterMenu* menu, std::uint32_t index, std::uint32_t count, bool fromContainer) {
            if (!fromContainer) {
                const auto* entry = menu->GetInventoryItemByListIndex(false, index);
                auto* player = RE::PlayerCharacter::GetSingleton();
                if (entry && player && std::ranges::any_of(menu->playerInv.stackedEntries, [entry](const auto& real) { return &real == entry; })) {
                    const auto* item = RE::BGSInventoryInterface::GetSingleton()->RequestInventoryItem(entry->invHandle.id);
                    const std::vector<std::uint32_t> indices(entry->stackIndex.begin(), entry->stackIndex.end());
                    if (item && HasLockedStacks(*player, item->object, indices)) {
                        LockedNotice();
                        return;
                    }
                }
            }
            g_transfer(menu, index, count, fromContainer);
        }

        std::optional<Stack> Selected() {
            if (Modal()) return {};
            if (auto menu = menurefs::Get<RE::ExamineMenu>(); menu && menu->OnStack()) {
                if (menu->textEntry || menu->virtualKeyboardPendingEvt || !menu->inputEventHandlingEnabled || !menu->IsMenuDisplayEnabled()) return {};
                return ExamineStack(*menu);
            }
            return PipboyStack();
        }

        struct UIDChange {
            std::uint32_t oldOwner, newOwner, object;
            std::uint16_t oldUID, newUID;
        };
        static_assert(sizeof(UIDChange) == 0x10);

        class Watch : public RE::BSInputEventUser, public RE::BSTEventSink<UIDChange> {
            bool ShouldHandleEvent(const RE::InputEvent* event) override { return event && event->eventType == RE::INPUT_EVENT_TYPE::kButton; }
            void OnButtonEvent(const RE::ButtonEvent* event) override {
                if (!event || event->disabled || !event->QJustPressed() || lists::typing::Active(lists::typing::Target::Pipboy) ||
                    lists::typing::Active(lists::typing::Target::Workbench))
                    return;
                // The pad's lock is R3, on the Inspect screen only: no stock Inspect button takes it (InspectCard's lock hint).
                const auto code = event->GetBSButtonCode();
                const bool examine = menurefs::IsOpen<RE::ExamineMenu>();
                const auto [key, modifiers] = LockKey();
                const bool keyboard = event->device == RE::INPUT_DEVICE::kKeyboard && key && static_cast<int>(event->idCode) == key &&
                                      (!modifiers || modifiers == HeldModifiers());
                if (!Installed() || (!keyboard && !(code == RE::BS_BUTTON_CODE::kRStick && event->device == RE::INPUT_DEVICE::kGamepad && examine))) return;
                auto* player = RE::PlayerCharacter::GetSingleton();
                if (const auto selected = Selected(); selected && player) ToggleStack(*player, selected->object, selected->stackIndex);
            }
            RE::BSEventNotifyControl ProcessEvent(const UIDChange& event, RE::BSTEventSource<UIDChange>*) override {
                std::lock_guard lock(g_mutex);
                g_locks.Move({event.oldOwner, event.object, event.oldUID}, {event.newOwner, event.object, event.newUID});
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        Watch g_watch;
    }

    bool Locked(const RE::TESBoundObject* object, const RE::ExtraDataList* extra) {
        const auto key = Identity(object, extra);
        if (!key.uid || !Enabled()) return false;
        std::lock_guard lock(g_mutex);
        return g_locks.Contains(key);
    }

    bool Installed() { return g_installed && Enabled(); }

    std::pair<int, int> LockKey() {
        const auto [key, modifiers] = fusionui::keys::CurrentHotkey(kProvider, kKeyID);
        // Mouse and pad binds are left to each menu's own pad button.
        return key > 0 && key < 256 ? std::pair{key, modifiers} : std::pair{0, 0};
    }

    std::string LockKeyName() {
        const auto [key, modifiers] = LockKey();
        if (!key) return {};
        fusionui::keys::Binding binding;
        binding.key = fusionui::keys::FromVirtualKey(static_cast<unsigned>(key));
        binding.modifiers = modifiers;
        return fusionui::keys::ChordName(binding);
    }

    void ToggleStack(RE::TESObjectREFR& ownerRef, RE::TESBoundObject* object, std::uint32_t stackIndex) {
        if (!object) return;
        F4SE::GetTaskInterface()->AddTask([handle = ownerRef.GetHandle(), object, stackIndex] {
            if (!g_installed) {
                Notice("$FusionHUD_LockUnavailable", "Item locks are unavailable");
                return;
            }
            auto owner = handle.get();
            if (!owner || !owner->inventoryList) return;
            const StackData* stack{};
            std::uint32_t count{};
            Key key;
            {
                RE::BSAutoReadLock lock{owner->inventoryList->rwLock};
                for (auto& item : owner->inventoryList->data) {
                    if (item.object != object || item.IsQuestObject(stackIndex)) continue;
                    stack = StackAt(item, stackIndex);
                    if (stack && stack->count) {
                        count = stack->count;
                        key = Identity(object, stack->extra.get());
                    } else stack = nullptr;
                    break;
                }
            }
            if (!stack) return;
            if (!key.uid || !key.owner) {
                using Next = std::uint16_t (*)(const RE::TESObjectREFR*);
                static REL::Relocation<Next> next{ids::ItemLocks::FindNextUniqueID};
                const auto uid = next(owner.get());
                if (!uid) {
                    Notice("$FusionHUD_LockUnavailable", "Item locks are unavailable");
                    return;
                }
                Match match(stack, count);
                WriteUID write(uid, owner->formID);
                owner->FindAndWriteStackDataForInventoryItem(object, match, write);
                key = write.key;
            }
            if (!key.uid) return;
            bool locked;
            {
                std::lock_guard lock(g_mutex);
                locked = g_locks.Toggle(key);
            }
            if (locked) LockedNotice();
            else Notice("$FusionHUD_ItemUnlocked", "Item unlocked");
            Refresh(object);
        });
    }

    std::optional<Stack> ExamineStack(RE::ExamineMenu& menu) {
        auto owner = menu.inventorySource.get();
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!owner || owner.get() != player || !player->inventoryList) return {};
        RE::TESBoundObject* object{};
        std::uint32_t stackIndex{};
        if (menu.inspectMode) {
            object = menu.GetCurrentObj();
            stackIndex = menu.modStack;
        } else {
            const auto index = menu.GetSelectedIndex();
            if (index >= menu.invInterface.stackedEntries.size()) return {};
            const auto& entry = menu.invInterface.stackedEntries[index];
            const auto* item = RE::BGSInventoryInterface::GetSingleton()->RequestInventoryItem(entry.invHandle.id);
            if (!item || entry.stackIndex.empty()) return {};
            object = item->object;
            stackIndex = reinterpret_cast<const RE::BSTSmallArray<std::uint16_t, 4>&>(entry.stackIndex)[0];
        }
        if (!object) return {};
        RE::BSAutoReadLock lock{player->inventoryList->rwLock};
        for (const auto& item : player->inventoryList->data)
            if (item.object == object)
                if (const auto* stack = StackAt(item, stackIndex); stack && stack->count) return Stack{object, stack->extra.get(), stackIndex};
        return {};
    }

    std::optional<Stack> PipboyStack() {
        // Every hint on the selected row (Lock, Set Offhand) hangs on this: the first check that fails is logged on change.
        static std::string_view said;
        const auto fail = [](std::string_view why) -> std::optional<Stack> {
            if (why != said) spdlog::info("pipboy selection: none ({})", said = why);
            return {};
        };
        auto* ui = RE::UI::GetSingleton();
        auto menu = ui ? menurefs::Get<RE::PipboyMenu>() : nullptr;
        using Value = Scaleform::GFx::Value;
        Value pageID, page, list, entries, entry, node, selected;
        const auto dataPage = [](const Value& data, Value& out) {
            return data.IsObject() && data.GetMember("CurrentPage", &out) && out.IsNumber();
        };
        if (Modal()) return fail("a modal is up");
        if (menurefs::IsOpen<RE::ExamineMenu>()) return fail("ExamineMenu is open");
        if (!menu || !menu->OnStack()) return fail("no Pip-Boy menu");
        if (menu->disableInputCounter || menu->showingModalMessage || menu->pipboyHiddenByAnotherMenu) return fail("the Pip-Boy is blocked");
        // The page getter is on the AS3 PipboyMenu at root.Menu_mc (menuObj first, as MapAreas does); dataObj has no
        // CurrentPage in game. Only inventory rows resolve through PipboyNodeOf below, so no page number is needed.
        if (dataPage(menu->dataObj, pageID) && pageID.GetNumber() != 1) return fail("not the INV page");
        if (!(menu->menuObj.IsObject() && menu->menuObj.GetMember("CurrentPage", &page) && page.IsObject())) {
            Value root;
            if (!menu->uiMovie || !menu->uiMovie->GetVariable(&root, "root.Menu_mc") || !root.IsObject() || !root.GetMember("CurrentPage", &page) ||
                !page.IsObject())
                return fail("no CurrentPage on menuObj or root.Menu_mc");
        }
        if (!page.GetMember("List_mc", &list) || !list.IsObject()) return fail("no CurrentPage.List_mc");
        if (!list.GetMember("entryList", &entries) || !entries.IsArray()) return fail("no List_mc.entryList");
        // AS3 int/uint members arrive as Int/UInt, not Number (selectedIndex never passed IsNumber).
        const auto number = [](const Value& v) -> std::optional<double> {
            if (v.IsNumber()) return v.GetNumber();
            if (v.IsInt()) return v.GetInt();
            if (v.IsUInt()) return v.GetUInt();
            return {};
        };
        const auto index = list.GetMember("selectedIndex", &selected) ? number(selected) : std::nullopt;
        if (!index) return fail("no List_mc.selectedIndex");
        if (*index < 0 || *index >= entries.GetArraySize() || !entries.GetElement(static_cast<std::uint32_t>(*index), &entry)) return fail("selectedIndex out of range");
        const auto nodeID = entry.GetMember("nodeID", &node) ? number(node) : std::nullopt;
        if (!nodeID) return fail("the entry has no nodeID");
        const auto found = lists::PipboyNodeOf(static_cast<std::uint32_t>(*nodeID));
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!found) return fail("no inventory item for the nodeID");
        if (!player || !player->inventoryList) return fail("no player inventory");
        const auto item = lists::ItemCopy(found->handle);
        if (!item || item->object != found->object) return fail("the item handle went stale");
        const auto* stack = StackAt(*item, found->stackIndex);
        if (!stack || stack != found->stack) return fail("the stack went stale");
        if (said != "found") spdlog::info("pipboy selection: {}", said = "found");
        return Stack{found->object, stack->extra.get(), found->stackIndex};
    }

    void Import(const std::uint32_t* triples, std::uint32_t count) {
        if (!triples) return;
        std::lock_guard lock(g_mutex);
        for (std::uint32_t i = 0; i < count; ++i) {
            const auto* key = triples + 3 * i;
            if (key[2] <= 0xFFFF) g_locks.Add({key[0], key[1], static_cast<std::uint16_t>(key[2])});
        }
        if (count) spdlog::info("item locks: imported {} from another save record", count);
    }

    void Install() {
        if (g_installed) return;
        auto* controls = RE::MenuControls::GetSingleton();
        if (!controls) return;
        REL::Relocation<std::uintptr_t> removeAll{RE::ID::TESObjectREFR::RemoveAllItems};
        if (!fusionframework::hooks::Install({removeAll.address(), reinterpret_cast<void*>(&RemoveAllItems), reinterpret_cast<void**>(&g_removeAll)},
                                             "item locks"))
            return;
        REL::Relocation<std::uintptr_t> player{RE::VTABLE::PlayerCharacter[0]};
        ArmAndWrite(player, 0x6D, g_remove, &RemoveItem);
        REL::Relocation<std::uintptr_t> barter{RE::VTABLE::BarterMenu[0]};
        ArmAndWrite(barter, 0x15, g_transfer, &TransferBarterItem);
        using Source = RE::BSTEventSource<UIDChange>* (*)();
        static REL::Relocation<Source> source{ids::ItemLocks::UniqueIDChangeSource};
        source()->RegisterSink(&g_watch);
        inputhandlers::Register(&g_watch);
        fusionui::keys::RegisterHandledHotkey(kProvider, "Fusion HUD", {kKeyID, i18n::Text("$FusionHUD_KeyLockItem", "Lock / Unlock Item"), 'L'},
                                              [](fusionui::keys::Binding& binding) {
                                                  binding.trigger = "press";
                                                  binding.contexts = {"Pip-Boy", "Inspect", "Containers", "Barter"};
                                                  binding.conditions = i18n::Text("$FusionHUD_KeyLockItemWhen",
                                                                                  "Item Locks on; one of your items selected in the Pip-Boy, Inspect or a trade.");
                                              });
        g_installed = true;
        spdlog::info("item locks: installed");
    }

    void Save(const F4SE::SerializationInterface* serial) {
        std::vector<std::uint32_t> words;
        {
            std::lock_guard lock(g_mutex);
            words = g_locks.Encode();
        }
        if (!serial->OpenRecord(kRecord, kVersion) ||
            (!words.empty() && !serial->WriteRecordData(words.data(), static_cast<std::uint32_t>(words.size() * sizeof(words[0])))))
            spdlog::error("item locks: could not save the locks");
    }

    void Load(const F4SE::SerializationInterface* serial, std::uint32_t version, std::uint32_t length) {
        if (version != kVersion || length % 12 || length / 12 > 65535) {
            spdlog::error("item locks: invalid co-save record");
            return;
        }
        std::vector<std::uint32_t> words(length / 4);
        if (length && serial->ReadRecordData(words.data(), length) != length) return;
        const auto decoded = Locks::Decode(words);
        if (!decoded) {
            spdlog::error("item locks: corrupt co-save identities");
            return;
        }
        std::lock_guard lock(g_mutex);
        for (const auto old : decoded->keys) {
            const auto owner = serial->ResolveFormID(old.owner), object = serial->ResolveFormID(old.object);
            if (owner && object) g_locks.Add({*owner, *object, old.uid});
        }
    }

    void Revert() {
        std::lock_guard lock(g_mutex);
        g_locks.keys.clear();
    }
}
