#include "pch.h"
#include "inspect/Rename.h"
#include "fusionui/fo4/MenuRefs.h"
#include "hud/Settings.h"
#include "inspect/core/RenameRules.h"
#include "hud/InputHandlers.h"

#include <cstring>

namespace fusionhud::inspect::rename {
    namespace {
        namespace menurefs = fusionui::fo4::menurefs;
        using Value = Scaleform::GFx::Value;
        using Stack = RE::BGSInventoryItem::Stack;
        constexpr auto kNativeSetName = "FusionHUDNativeSetName";

        // Text entry this module switched on; ExamineMenu's own SetName never runs in Inspect.
        bool g_textEntry{};
        std::string g_startName;

        bool Enabled() { return settings::Effective()->GetBool("InspectRename", "bEnabled", true); }

        menurefs::Ref<RE::ExamineMenu> Inspect() {
            auto menu = RE::UI::GetSingleton() ? menurefs::Get<RE::ExamineMenu>() : nullptr;
            return menu && menu->OnStack() ? menu : nullptr;
        }

        void SetTextEntry(RE::ExamineMenu* menu, bool enabled) {
            if (menu) menu->textEntry = enabled;
            if (g_textEntry == enabled) return;
            if (auto* controls = RE::ControlMap::GetSingleton()) controls->SetTextEntryMode(enabled);
            g_textEntry = enabled;
        }

        // The engine will not rename an item whose name a quest or message supplies.
        bool CanSetCustomName(const RE::ExtraDataList* list) {
            const auto* extra = list ? list->GetByType<RE::ExtraTextDisplayData>() : nullptr;
            return !extra || (!extra->displayNameText && !extra->ownerQuest);
        }

        // ExtraTextDisplayData marked kCustomName, as a workbench rename writes it; it travels with the item.
        void SetCustomName(RE::ExtraDataList& list, const char* name) {
            auto* extra = list.GetByType<RE::ExtraTextDisplayData>();
            if (!extra) {
                extra = new RE::ExtraTextDisplayData();
                REX::EMPLACE_VTABLE(extra);
                extra->type = decltype(extra->type){RE::EXTRA_DATA_TYPE::kTextDisplayData};
                extra->displayNameText = nullptr;
                extra->ownerQuest = nullptr;
                extra->textPairs = nullptr;
                list.AddExtra(extra);
            }
            extra->displayName = RE::BSFixedStringCS{name};
            extra->ownerInstance = decltype(extra->ownerInstance){RE::ExtraTextDisplayData::DisplayDataType::kCustomName};
            extra->customNameLength = static_cast<std::uint16_t>(std::strlen(name));
        }

        struct Selection {
            RE::ObjectRefHandle owner;
            RE::TESBoundObject* object{};
            RE::BSTSmartPointer<Stack> stack;
        };

        // Any weapon or armor stack, including items that never wear such as the stored-frame chassis.
        std::optional<Selection> Select(RE::ExamineMenu& menu) {
            // GetCurrentObj reads itemList's selectedIndex unchecked; an engine-opened Inspect registers the list late.
            if (!menu.itemList.IsObject()) return std::nullopt;
            const auto owner = menu.inventorySource.get();
            auto* object = menu.GetCurrentObj();
            if (!owner || !object || (!object->As<RE::TESObjectWEAP>() && !object->As<RE::TESObjectARMO>()) || !owner->inventoryList)
                return std::nullopt;
            const RE::BSAutoReadLock lock{owner->inventoryList->rwLock};
            for (auto& item : owner->inventoryList->data) {
                if (item.object != object) continue;
                std::uint32_t index{};
                for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get(), ++index)
                    if (index == menu.modStack && stack->count)
                        return Selection{owner->GetHandle(), object, RE::BSTSmartPointer<Stack>(stack)};
            }
            return std::nullopt;
        }

        class MatchStack : public RE::BGSInventoryItem::StackDataCompareFunctor {
        public:
            explicit MatchStack(const Stack* stack) : stack_(stack) {}
            bool CompareData(const Stack& stack) override { return &stack == stack_ && stack.count > 0; }

        private:
            const Stack* stack_;
        };

        // Engine defaults, as RenameCurrent uses them: split one item off a larger stack.
        class WriteName : public RE::BGSInventoryItem::StackDataWriteFunctor {
        public:
            explicit WriteName(const std::string& name) : name_(name) {}
            void WriteDataImpl(RE::TESBoundObject&, Stack& stack) override {
                if (!stack.extra) stack.extra.reset(new RE::ExtraDataList());
                if (!CanSetCustomName(stack.extra.get())) return;
                SetCustomName(*stack.extra, name_.c_str());
                written = true;
            }
            bool written{};

        private:
            const std::string& name_;
        };

        bool Rename(RE::ExamineMenu& menu, const std::string& name) {
            const auto selected = Select(menu);
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto owner = selected ? selected->owner.get() : nullptr;
            if (!selected || !player || selected->owner != player->GetHandle() || !owner) return false;
            MatchStack match(selected->stack.get());
            WriteName write(name);
            owner->FindAndWriteStackDataForInventoryItem(selected->object, match, write);
            return write.written;
        }

        // Stands in for BGSCodeObj.SetName. Outside Inspect it defers to the engine's function; in Inspect it does what
        // that function does at a workbench: the first call starts text entry, the next commits the typed name (if any).
        class SetNameHandler : public Scaleform::GFx::FunctionHandler {
            void Call(const Params& params) override {
                auto menu = Inspect();
                if (!menu) return;
                if (!menu->inspectMode) {
                    Value code;
                    if (menu->menuObj.GetMember("BGSCodeObj", &code) && code.HasMember(kNativeSetName))
                        code.Invoke(kNativeSetName, params.retVal, params.args, params.argCount);
                    return;
                }
                if (!menu->textEntry) {
                    Value field, text;
                    g_startName = menu->menuObj.GetMember("ItemName_tf", &field) && field.GetMember("text", &text) && text.IsString()
                                      ? text.GetString()
                                      : "";
                    SetTextEntry(menu.get(), true);
                    spdlog::info("inspect rename: editing {}", menu->GetCurrentName() ? menu->GetCurrentName() : "");
                    return;
                }
                const auto name = params.argCount > 0 && params.args[0].IsString() ? CleanName(params.args[0].GetString()) : std::nullopt;
                const bool renamed = name && Rename(*menu, *name);
                SetTextEntry(menu.get(), false);
                if (renamed) {
                    menu->UpdateItemCard(false);
                    menu->UpdateItemList(menu->GetSelectedIndex());
                }
                spdlog::info("inspect rename: {}", renamed ? std::format("renamed to \"{}\"", *name) : std::string{"closed without a change"});
            }
        };

        SetNameHandler g_setName;

        void WrapSetName(RE::ExamineMenu& menu) {
            Value code, existing;
            if (!menu.uiMovie || !menu.menuObj.GetMember("BGSCodeObj", &code) || !code.IsObject() || code.HasMember(kNativeSetName) ||
                !code.GetMember("SetName", &existing))
                return;
            Value replacement;
            menu.uiMovie->CreateFunction(&replacement, &g_setName);
            code.SetMember(kNativeSetName, existing);
            code.SetMember("SetName", replacement);
        }

        // Text entry keeps Cancel from reaching the menu, as it does at a workbench, so Tab / Escape / B are caught here
        // on release, after their press has already been swallowed.
        void Cancel() {
            auto menu = Inspect();
            if (menu && menu->textEntry) {
                const Value previous{g_startName.c_str()};
                menu->menuObj.Invoke("CancelVirtualKeyboardNameEdit", nullptr, &previous, 1);
            }
            SetTextEntry(menu.get(), false);
            spdlog::info("inspect rename: cancelled");
        }

        class Watch : public RE::BSInputEventUser, public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
            bool ShouldHandleEvent(const RE::InputEvent* event) override { return event && event->eventType == RE::INPUT_EVENT_TYPE::kButton; }
            void OnButtonEvent(const RE::ButtonEvent* event) override {
                if (!event) return;
                const auto code = event->GetBSButtonCode();
                if (g_textEntry) {
                    if (event->QReleased() &&
                        (code == RE::BS_BUTTON_CODE::kTab || code == RE::BS_BUTTON_CODE::kEscape || code == RE::BS_BUTTON_CODE::kBButton))
                        Cancel();
                    return;
                }
                if (event->QJustPressed() && (code == RE::BS_BUTTON_CODE::kV || code == RE::BS_BUTTON_CODE::kYButton)) Start();
            }
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                if (!event.opening && event.menuName == RE::ExamineMenu::MENU_NAME) SetTextEntry(nullptr, false);
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    bool CanRename(RE::ExamineMenu& menu) {
        if (!Enabled() || !menu.inspectMode || menu.textEntry || menu.virtualKeyboardPendingEvt || !menu.inputEventHandlingEnabled ||
            menurefs::IsOpen("B21_CNDRepair") || menurefs::IsOpen<RE::PauseMenu>() || menurefs::IsOpen<RE::Console>() ||
            menurefs::IsOpen<RE::MessageBoxMenu>())
            return false;
        const auto selected = Select(menu);
        auto* player = RE::PlayerCharacter::GetSingleton();
        return selected && player && selected->owner == player->GetHandle() && CanSetCustomName(selected->stack->extra.get());
    }

    void Start() {
        auto menu = Inspect();
        if (!menu || !CanRename(*menu)) return;
        WrapSetName(*menu);
        // The stock setter turns ItemName_tf into an input field and calls BGSCodeObj.SetName().
        menu->menuObj.SetMember("enteringText", Value{true});
    }

    void Install() {
        static bool installed{};
        auto* ui = RE::UI::GetSingleton();
        auto* controls = RE::MenuControls::GetSingleton();
        if (installed || !ui || !controls) return;
        static Watch watch;
        inputhandlers::Register(&watch);
        ui->RegisterSink<RE::MenuOpenCloseEvent>(&watch);
        installed = true;
        spdlog::info("inspect rename: input registered (V / Y)");
    }
}
