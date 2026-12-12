#include "pch.h"
#include "inspect/Inspect.h"
#include "inspect/Workbenches.h"
#include "GameIDs.h"
#include "fusionframework/Hooks.h"
#include "fusionui/Keybindings.h"
#include "fusionui/fo4/MenuRefs.h"
#include "hud/ButtonBar.h"
#include "hud/InputHandlers.h"
#include "hud/Settings.h"
#include "hud/UiText.h"
#include "lists/Parts.h"
#include "lists/Typing.h"

#include <RE/B/BGSComponent.h>
#include <RE/B/BGSInventoryItem.h>
#include <RE/B/BGSInventoryList.h>
#include <RE/T/TESObjectMISC.h>

#include <atomic>
#include <map>
#include <vector>

// Scrap Items at the weapons and armor benches: the item list switches to the player's junk, which the bench's own
// Scrap turns into components one item at a time, and Scrap All Junk does every unlocked stack at once.
namespace fusionhud::inspect {
    namespace {
        using Value = Scaleform::GFx::Value;
        using Params = Scaleform::GFx::FunctionHandler::Params;
        namespace menurefs = fusionui::fo4::menurefs;
        constexpr const char* kProvider = "FusionHUD";
        constexpr const char* kModeKeyID = "scrapItemsKey";
        constexpr const char* kAllKeyID = "scrapAllJunkKey";
        constexpr int kHintSlot = 2;
        constexpr std::uintptr_t kScrapItemCall = 0x1E;  // ExamineMenu's Call opcode behind BGSCodeObj.ScrapItem
        // The game's layout; CommonLib's member comment says 0x420.
        static_assert(offsetof(RE::ExamineMenu, scrappingArray) == 0x428);

        std::atomic_bool g_available{}, g_scrapMode{};
        bool g_hintsShown{}, g_savedRename{true};

        using Call = void (*)(RE::ExamineMenu*, const Params&);
        using Valid = bool (*)(RE::ExamineMenu*, const RE::BGSInventoryItem&, std::uint32_t);
        using Scrap = void (*)(RE::ExamineMenu*, std::uint32_t);
        using Yield = void (*)(RE::ExamineMenu*);
        Call g_call{};
        Valid g_valid{};
        Scrap g_scrap{};
        Yield g_yield{};

        bool Enabled() { return settings::Effective()->GetBool("Workbench", "bScrapItems", true); }

        void Notice(std::string_view key, std::string_view english) {
            const auto text = i18n::Text(key, english);
            RE::SendHUDMessage::ShowHUDMessage(text.c_str(), nullptr, true, false);
        }

        // What one of the item scraps into, as the workshop counts it.
        std::vector<std::pair<RE::TESBoundObject*, std::uint32_t>> Components(const RE::TESBoundObject* object) {
            std::vector<std::pair<RE::TESBoundObject*, std::uint32_t>> parts;
            auto* misc = object ? const_cast<RE::TESBoundObject*>(object)->As<RE::TESObjectMISC>() : nullptr;
            if (!misc || !misc->componentData || misc->IsLooseMod()) return parts;
            for (const auto& [form, value] : *misc->componentData) {
                auto* component = form ? form->As<RE::BGSComponent>() : nullptr;
                if (component && component->scrapItem && value.i > 0) parts.emplace_back(component->scrapItem, value.i);
            }
            return parts;
        }

        bool Junk(const RE::BGSInventoryItem& item, std::uint32_t stack) {
            return !Components(item.object).empty() && !const_cast<RE::BGSInventoryItem&>(item).IsQuestObject(stack);
        }

        // The weapons / armor bench's own item list, not a mod list, Inspect or a recipe bench.
        bool ItemList(RE::ExamineMenu& menu) {
            Value level;
            return workbenches::IsExamineMenu(menu) && !menu.inspectMode && menu.workbenchRef && menu.menuObj.IsObject() &&
                   menu.menuObj.GetMember("inventoryLevel", &level) && level.IsBoolean() && level.GetBoolean() &&
                   menu.inventorySource.get().get() == RE::PlayerCharacter::GetSingleton();
        }

        bool CanAct(const RE::ExamineMenu& menu) {
            return menu.OnStack() && menu.inputEventHandlingEnabled && menu.IsMenuDisplayEnabled() && !menu.textEntry &&
                   !menu.virtualKeyboardPendingEvt && !menu.queueHide && !menu.hiding && !menurefs::IsOpen<RE::ExamineConfirmMenu>() &&
                   !menurefs::IsOpen<RE::MessageBoxMenu>() && !menurefs::IsOpen<RE::Console>() && !menurefs::IsOpen<RE::PauseMenu>();
        }

        bool HasJunk(RE::PlayerCharacter& player) {
            RE::BSAutoReadLock lock{player.inventoryList->rwLock};
            for (auto& entry : player.inventoryList->data) {
                std::uint32_t index{};
                for (auto* stack = entry.stackData.get(); stack; stack = stack->nextStack.get(), ++index)
                    if (stack->count && Junk(entry, index)) return true;
            }
            return false;
        }

        struct Stack {
            RE::TESBoundObject* object{};
            std::uint32_t stack{}, count{};
        };

        std::vector<Stack> UnlockedJunk(RE::PlayerCharacter& player) {
            std::vector<Stack> junk;
            RE::BSAutoReadLock lock{player.inventoryList->rwLock};
            for (auto& entry : player.inventoryList->data) {
                const auto first = junk.size();
                std::uint32_t index{};
                for (auto* stack = entry.stackData.get(); stack; stack = stack->nextStack.get(), ++index)
                    if (stack->count && Junk(entry, index) && !itemlocks::Locked(entry.object, stack->extra.get()))
                        junk.push_back({entry.object, index, stack->count});
                // Removing a stack renumbers the ones after it, so each item's stacks go last to first.
                std::reverse(junk.begin() + static_cast<std::ptrdiff_t>(first), junk.end());
            }
            return junk;
        }

        std::uint32_t ScrapAllJunk() {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || !player->inventoryList) return 0;
            std::map<RE::TESBoundObject*, std::int64_t> yield;
            std::uint32_t scrapped{};
            for (const auto& junk : UnlockedJunk(*player)) {
                if (junk.count > INT32_MAX) continue;
                const auto before = player->inventoryList->GetItemCount(junk.object);
                RE::TESObjectREFR::RemoveItemData remove{junk.object, static_cast<std::int32_t>(junk.count)};
                remove.stackData.push_back(junk.stack);
                player->RemoveItem(remove);
                const auto after = player->inventoryList->GetItemCount(junk.object);
                // Only what actually left the inventory yields components.
                const auto removed = before > after ? std::min(before - after, junk.count) : 0U;
                if (!removed) continue;
                scrapped += removed;
                for (const auto& [part, each] : Components(junk.object)) yield[part] += std::int64_t{removed} * each;
            }
            for (const auto& [part, total] : yield)
                if (total > 0 && total <= INT32_MAX)
                    player->AddObjectToContainer(part, {}, static_cast<std::int32_t>(total), nullptr, RE::ITEM_REMOVE_REASON::kNone);
            spdlog::info("scrap all junk: {} item(s) into {} component type(s)", scrapped, yield.size());
            return scrapped;
        }

        // UI thread. The list is rebuilt through IsValidInventoryItem, which reads the mode.
        void SetMode(RE::ExamineMenu& menu, bool scrap) {
            if (g_scrapMode == scrap) return;
            Value rename;
            if (scrap) {
                g_savedRename = !menu.menuObj.GetMember("allowRename", &rename) || !rename.IsBoolean() || rename.GetBoolean();
                menu.menuObj.SetMember("allowRename", Value{false});
            } else {
                menu.menuObj.SetMember("allowRename", Value{g_savedRename});
            }
            g_scrapMode = scrap;
            menu.UpdateItemList(0);
            menu.menuObj.Invoke("UpdateButtons");
        }

        // UI thread.
        void ToggleMode() {
            auto menu = RE::UI::GetSingleton() ? menurefs::Get<RE::ExamineMenu>() : nullptr;
            if (!menu || !Enabled() || !ItemList(*menu) || !CanAct(*menu)) return;
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!g_scrapMode && (!player || !player->inventoryList || !HasJunk(*player))) {
                Notice("$FusionHUD_NoJunkToScrap", "You have no junk to scrap.");
                return;
            }
            SetMode(*menu, !g_scrapMode);
        }

        class Confirmed final : public RE::ExamineConfirmMenu::ICallback {
        public:
            explicit Confirmed(RE::ExamineMenu* menu) : ICallback(menu), bench_(menu->workbenchRef->GetHandle()) {}
            void OnAccept() override {
                auto menu = menurefs::Get<RE::ExamineMenu>();
                if (!menu || !menu->OnStack() || !menu->workbenchRef || menu->workbenchRef->GetHandle() != bench_) return;
                F4SE::GetTaskInterface()->AddTask([] {
                    if (ScrapAllJunk()) Notice("$FusionHUD_JunkScrapped", "Your junk was scrapped.");
                    else Notice("$FusionHUD_NoJunkToScrap", "You have no junk to scrap.");
                    F4SE::GetTaskInterface()->AddUITask([] {
                        if (auto menu = menurefs::Get<RE::ExamineMenu>(); menu && menu->OnStack()) menu->UpdateItemList(0);
                    });
                });
            }

        private:
            RE::ObjectRefHandle bench_;
        };

        // UI thread.
        void AskScrapAll() {
            auto menu = RE::UI::GetSingleton() ? menurefs::Get<RE::ExamineMenu>() : nullptr;
            if (!menu || !g_scrapMode || !ItemList(*menu) || !CanAct(*menu)) return;
            const auto question = i18n::Text("$FusionHUD_ScrapAllJunkQuestion", "Scrap all your junk into components? Locked items are kept.");
            const auto button = i18n::Text("$FusionHUD_ScrapAllJunk", "Scrap All Junk");
            menu->ShowConfirmMenu(new RE::ExamineConfirmMenu::InitData{question.c_str(), button.c_str(), RE::ExamineConfirmMenu::CONFIRM_TYPE::kSimple},
                                  new Confirmed(menu.get()));
        }

        // The selected stack, when it may not be scrapped: locked, or junk that yields nothing.
        bool Refused(RE::ExamineMenu& menu) {
            const auto selected = itemlocks::ExamineStack(menu);
            if (!selected) return false;
            if (itemlocks::Locked(selected->object, selected->extra)) {
                Notice("$FusionHUD_ItemLocked", "Item locked");
                return true;
            }
            if (selected->object && selected->object->Is(RE::ENUM_FORM_ID::kMISC) && Components(selected->object).empty()) {
                Notice("$FusionHUD_NoScrapYield", "This item yields no components.");
                return true;
            }
            return false;
        }

        void ExamineCall(RE::ExamineMenu* menu, const Params& params) {
            // Before the confirm, so a locked item is never offered.
            if (reinterpret_cast<std::uintptr_t>(params.userData) == kScrapItemCall && !menu->inspectMode && Refused(*menu)) return;
            g_call(menu, params);
        }

        bool IsValidInventoryItem(RE::ExamineMenu* menu, const RE::BGSInventoryItem& item, std::uint32_t stack) {
            if (g_scrapMode && !menu->inspectMode && item.object) return Junk(item, stack);
            return g_valid(menu, item, stack);
        }

        // The stock calculator only knows equipment recipes.
        void BuildScrappingArray(RE::ExamineMenu* menu) {
            const auto* object = menu->GetCurrentObj();
            if (!object || !object->Is(RE::ENUM_FORM_ID::kMISC)) return g_yield(menu);
            menu->scrappingArray.clear();
            for (const auto& [part, each] : Components(object)) menu->scrappingArray.emplace_back(part, each);
        }

        // The game credits the components before it removes the item, so a refused removal would hand them out for free.
        void ScrapCurrentItem(RE::ExamineMenu* menu, std::uint32_t index) {
            if (index != menu->GetSelectedIndex() || Refused(*menu)) return;
            const auto* object = menu->GetCurrentObj();
            if (object && object->Is(RE::ENUM_FORM_ID::kMISC) && menu->scrappingArray.empty()) return;
            g_scrap(menu, index);
        }

        std::string KeyName(const char* id) {
            const auto [key, modifiers] = fusionui::keys::CurrentHotkey(kProvider, id);
            if (key <= 0 || key >= 256) return {};
            fusionui::keys::Binding binding;
            binding.key = fusionui::keys::FromVirtualKey(static_cast<unsigned>(key));
            binding.modifiers = modifiers;
            return fusionui::keys::ChordName(binding);
        }

        void Refresh(RE::ExamineMenu& menu) {
            if (!workbenches::IsExamineMenu(menu)) return;
            const bool available = Enabled() && ItemList(menu);
            // The last junk scrapped: back to the bench's own list.
            if (g_scrapMode && available && menu.invInterface.stackedEntries.empty() && CanAct(menu)) SetMode(menu, false);
            if (available) {
                std::vector<hintbar::ExtraHint> hints;
                if (g_scrapMode) {
                    hints.push_back({KeyName(kModeKeyID), i18n::Text("$FusionHUD_ModifyItems", "Modify Items"), FUSIONUI_PAD_BACK, true, 0});
                    hints.push_back({KeyName(kAllKeyID), i18n::Text("$FusionHUD_ScrapAllJunk", "Scrap All Junk"), FUSIONUI_PAD_Y, true, 1});
                } else {
                    hints.push_back({KeyName(kModeKeyID), i18n::Text("$FusionHUD_ScrapItems", "Scrap Items"), FUSIONUI_PAD_BACK, true, 0});
                }
                buttonbar::SetExtraHints(std::move(hints), [](int index) { index == 0 ? ToggleMode() : AskScrapAll(); }, kHintSlot);
                g_hintsShown = true;
            } else if (std::exchange(g_hintsShown, false)) {
                buttonbar::SetExtraHints({}, nullptr, kHintSlot);
            }
            g_available = available;
        }

        int HeldModifiers() {
            const auto held = [](int vk) { return (::GetAsyncKeyState(vk) & 0x8000) != 0; };
            return (held(VK_SHIFT) ? 1 : 0) | (held(VK_CONTROL) ? 2 : 0) | (held(VK_MENU) ? 4 : 0);
        }

        bool Pressed(const RE::ButtonEvent& event, const char* id, RE::BS_BUTTON_CODE pad) {
            const auto [key, modifiers] = fusionui::keys::CurrentHotkey(kProvider, id);
            if (event.device == RE::INPUT_DEVICE::kGamepad) return event.GetBSButtonCode() == pad;
            return event.device == RE::INPUT_DEVICE::kKeyboard && key > 0 && key < 256 && static_cast<int>(event.idCode) == key &&
                   (!modifiers || modifiers == HeldModifiers());
        }

        // View on a pad is free on the item list (the workbench list takes it on a mod list); Y is Rename, which the
        // junk list turns off.
        class Keys final : public RE::BSInputEventUser {
            bool ShouldHandleEvent(const RE::InputEvent* event) override { return event && event->eventType == RE::INPUT_EVENT_TYPE::kButton; }
            void OnButtonEvent(const RE::ButtonEvent* event) override {
                if (!event || event->disabled || !event->QJustPressed() || !g_available || lists::typing::Active(lists::typing::Target::Workbench))
                    return;
                void (*action)() = nullptr;
                if (Pressed(*event, kModeKeyID, RE::BS_BUTTON_CODE::kBack)) action = [] { ToggleMode(); };
                else if (g_scrapMode && Pressed(*event, kAllKeyID, RE::BS_BUTTON_CODE::kYButton)) action = [] { AskScrapAll(); };
                if (!action) return;
                const_cast<RE::ButtonEvent*>(event)->disabled = true;
                F4SE::GetTaskInterface()->AddUITask(action);
            }
        };
        Keys g_keys;

        class CloseWatch : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                if (!event.opening && event.menuName == RE::ExamineMenu::MENU_NAME) {
                    g_scrapMode = false;
                    g_available = false;
                    if (std::exchange(g_hintsShown, false)) buttonbar::SetExtraHints({}, nullptr, kHintSlot);
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        void RegisterKey(const char* id, std::string label, int key, std::string when) {
            fusionui::keys::RegisterHandledHotkey(kProvider, "Fusion HUD", {id, std::move(label), key}, [when = std::move(when)](fusionui::keys::Binding& binding) {
                binding.trigger = "press";
                binding.contexts = {"Workbench"};
                binding.conditions = when;
            });
        }
    }

    void InstallWorkbenchScrap() {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) return;
        REL::Relocation<std::uintptr_t> scrap{ids::ItemLocks::ScrapCurrentItem}, yield{RE::ID::ExamineMenu::BuildWeaponScrappingArray};
        const std::array hooks{fusionframework::hooks::Hook{scrap.address(), reinterpret_cast<void*>(&ScrapCurrentItem), reinterpret_cast<void**>(&g_scrap)},
                               fusionframework::hooks::Hook{yield.address(), reinterpret_cast<void*>(&BuildScrappingArray), reinterpret_cast<void**>(&g_yield)}};
        if (!fusionframework::hooks::Install(hooks, "workbench scrap")) return;
        REL::Relocation<std::uintptr_t> examine{RE::VTABLE::ExamineMenu[0]};
        ArmAndWrite(examine, 0x01, g_call, &ExamineCall);
        ArmAndWrite(examine, 0x35, g_valid, &IsValidInventoryItem);
        static CloseWatch watch;
        ui->RegisterSink<RE::MenuOpenCloseEvent>(&watch);
        workbenches::HookAdvance<Refresh>();
        inputhandlers::Register(&g_keys);
        RegisterKey(kModeKeyID, i18n::Text("$FusionHUD_KeyScrapItems", "Scrap Items"), 'Z',
                    i18n::Text("$FusionHUD_KeyScrapItemsWhen", "[Workbench] bScrapItems on; a weapons or armor bench's item list. Switches it to your junk and back."));
        RegisterKey(kAllKeyID, i18n::Text("$FusionHUD_KeyScrapAllJunk", "Scrap All Junk"), 'T',
                    i18n::Text("$FusionHUD_KeyScrapAllJunkWhen", "[Workbench] bScrapItems on; a bench's junk list (Scrap Items)."));
        spdlog::info("workbench scrap: Scrap Items (Z / View) and Scrap All Junk (T / Y) installed ([Workbench] bScrapItems)");
    }
}
