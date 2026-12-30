#include "pch.h"
#include "inspect/WorkbenchQuantity.h"
#include "inspect/Workbenches.h"
#include "inspect/core/QuantityRules.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "fusionui/Tasks.h"
#include "fusionui/fo4/MenuRefs.h"
#include "fusionui/fo4/Style.h"
#include "fusionui/screens/InventoryModals.h"
#include "hud/Client.h"
#include "hud/Settings.h"
#include "hud/UiText.h"
#include "messagebox/core/MessageBox.h"

#include <algorithm>
#include <format>
#include <mutex>
#include <optional>
#include <vector>

namespace fusionhud::inspect::quantity {
    namespace {
        using Value = Scaleform::GFx::Value;
        namespace menurefs = fusionui::fo4::menurefs;
        constexpr auto kNativeBuild = "FusionHUDNativeStartBuildConfirm";
        constexpr auto kNativeScrap = "FusionHUDNativeScrapItem";
        constexpr auto kNativeAccept = "FusionHUDNativeAccept";
        constexpr auto kCooking = "CookingMenu";

        bool Enabled() { return settings::Effective()->GetBool("Workbench", "bCraftQuantity", false); }
        bool QuickFree() { return settings::Effective()->GetBool("Workbench", "bQuickFree", true); }

        // Main thread: the run and what it repeats on.
        struct Run {
            Runner steps;
            bool scrap{};
            std::string bench;
            const RE::BGSConstructibleObject* recipe{};
            RE::TESBoundObject* object{};
            int startCount{};
        };
        Run g_run;
        // The picker's question, kept until its answer arrives; main thread.
        std::optional<Run> g_asking;

        // The picker: written on the main thread, read by the render thread.
        struct Shared {
            std::uint64_t session{};
            bool open{}, scrap{};
            fusionui::core::inventory::Quantity quantity;
        };
        std::mutex g_mutex;
        Shared g_shared;

        menurefs::Ref<RE::ExamineMenu> Bench(std::string_view name) {
            auto menu = menurefs::Get<RE::ExamineMenu>(RE::BSFixedString{std::string(name).c_str()});
            return menu && menu->OnStack() ? menu : nullptr;
        }

        bool Call(RE::ExamineMenu& menu, const char* function, const Scaleform::GFx::FunctionHandler::Params* params = nullptr) {
            Value code;
            if (!menu.menuObj.GetMember("BGSCodeObj", &code) || !code.IsObject() || !code.HasMember(function)) return false;
            return params ? code.Invoke(function, params->retVal, params->args, params->argCount) : code.Invoke(function);
        }

        // RequirementListEntry's data: accountedFor / requiredCount, isPerk / hasPerk.
        std::optional<std::vector<Requirement>> Requirements(RE::ExamineMenu& menu) {
            Value entries;
            if (!menu.requirementsList.IsObject() || !menu.requirementsList.GetMember("entryList", &entries) || !entries.IsArray()) return std::nullopt;
            std::vector<Requirement> rows;
            for (std::uint32_t i = 0; i < entries.GetArraySize(); ++i) {
                Value entry, value;
                if (!entries.GetElement(i, &entry) || !entry.IsObject()) continue;
                const auto number = [&](const char* name) -> std::optional<double> {
                    if (!entry.GetMember(name, &value)) return std::nullopt;
                    if (value.IsNumber()) return value.GetNumber();
                    if (value.IsInt()) return value.GetInt();
                    if (value.IsUInt()) return value.GetUInt();
                    return std::nullopt;
                };
                const auto flag = [&](const char* name, bool fallback) { return entry.GetMember(name, &value) && value.IsBoolean() ? value.GetBoolean() : fallback; };
                const bool perk = flag("isPerk", false);
                const auto have = number("accountedFor"), need = number("requiredCount");
                // An unread cost would read as free and skip the build's confirm.
                if (!perk && (!have || !need)) return std::nullopt;
                rows.push_back({have.value_or(0.0), need.value_or(0.0), perk, flag("hasPerk", true)});
            }
            return rows;
        }

        int Craftable(RE::ExamineMenu& menu) {
            const auto rows = Requirements(menu);
            return rows ? quantity::Craftable(*rows) : 0;
        }

        menurefs::Ref<RE::ExamineMenu> ActiveBench() {
            for (const auto name : workbenches::kMenuNames)
                if (auto menu = Bench(name)) return menu;
            return nullptr;
        }

        // The fitted mod is the stock bench's to refuse.
        bool FittedSelected(RE::ExamineMenu& menu) {
            Value entry, state;
            if (!menu.modChoiceList.IsObject() || !menu.modChoiceList.GetMember("selectedEntry", &entry) || !entry.IsObject() ||
                !entry.GetMember("equipState", &state))
                return false;
            return (state.IsNumber() ? state.GetNumber() : state.IsInt() ? state.GetInt() : state.IsUInt() ? state.GetUInt() : 0) > 0;
        }

        const RE::BGSConstructibleObject* Recipe(RE::ExamineMenu& menu) {
            const auto* choice = menu.QCurrentModChoiceData();
            return choice ? choice->recipe : nullptr;
        }

        int StackCount(RE::ExamineMenu& menu) {
            Value entry, count;
            if (!menu.itemList.IsObject() || !menu.itemList.GetMember("selectedEntry", &entry) || !entry.IsObject() || !entry.GetMember("count", &count) ||
                !count.IsNumber())
                return 0;
            return static_cast<int>(count.GetNumber());
        }

        bool StillValid(const Run& run) {
            auto menu = Bench(run.bench);
            if (!menu || menu->inspectMode) return false;
            if (!run.scrap) return Recipe(*menu) == run.recipe && Craftable(*menu) >= 1;
            return menu->itemList.IsObject() && menu->GetCurrentObj() == run.object && StackCount(*menu) == run.startCount - run.steps.done;
        }

        void OpenPicker(Run run, int maximum) {
            {
                std::lock_guard lock(g_mutex);
                ++g_shared.session;
                g_shared.open = true;
                g_shared.scrap = run.scrap;
                g_shared.quantity = {maximum, StartValue(run.scrap, maximum)};
            }
            g_asking = std::move(run);
        }

        // Main thread: the picker's answer (0: cancelled).
        void Answer(int count) {
            {
                std::lock_guard lock(g_mutex);
                g_shared.open = false;
            }
            auto asked = std::exchange(g_asking, std::nullopt);
            if (!asked || count <= 0) return;
            auto menu = Bench(asked->bench);
            if (!menu) return;
            spdlog::info("workbench quantity: {} x{}", asked->scrap ? "scrap" : "craft", count);
            if (count == 1) {
                Call(*menu, asked->scrap ? kNativeScrap : kNativeBuild);
                return;
            }
            g_run = std::move(*asked);
            g_run.steps.Start(count);
        }

        bool Ask(RE::ExamineMenu& menu, bool scrap) {
            if (!Enabled() || g_run.steps.Active() || g_asking || menu.inspectMode) return false;
            Run run{.scrap = scrap, .bench = menu.menuName.c_str()};
            if (scrap) {
                run.object = menu.itemList.IsObject() ? menu.GetCurrentObj() : nullptr;
                run.startCount = StackCount(menu);
                if (!run.object || !AsksScrap(run.startCount)) return false;
                const int stack = run.startCount;
                OpenPicker(std::move(run), stack);
                return true;
            }
            run.recipe = Recipe(menu);
            const int craftable = Craftable(menu);
            if (!run.recipe || !AsksCraft(craftable)) return false;
            OpenPicker(std::move(run), craftable);
            return true;
        }

        // The engine's step still runs: only its confirm is answered.
        template <bool Scrap>
        class StepHandler : public Scaleform::GFx::FunctionHandler {
            void Call(const Params& params) override {
                auto menu = Scrap ? Bench(RE::ExamineMenu::MENU_NAME) : ActiveBench();
                if (!menu) return;
                // A free build the bench refused opened no confirm: the one this press opens is the player's to answer.
                if (g_run.steps.quick) g_run = {};
                if (const auto rows = Scrap ? std::nullopt : Requirements(*menu);
                    rows && QuickFree() && !g_run.steps.Active() && !g_asking && !menu->inspectMode && Free(*rows) && !FittedSelected(*menu)) {
                    g_run = {.bench = menu->menuName.c_str(), .recipe = Recipe(*menu)};
                    g_run.steps.StartQuick(Runner::Clock::now());
                    quantity::Call(*menu, kNativeBuild, &params);
                    return;
                }
                if ((Scrap || std::string_view{menu->menuName.c_str()} == kCooking) && Ask(*menu, Scrap)) return;
                quantity::Call(*menu, Scrap ? kNativeScrap : kNativeBuild, &params);
            }
        };
        StepHandler<false> g_build;
        StepHandler<true> g_scrap;

        // Stands in for the confirm's BGSCodeObj.onAcceptPress while the player answers a run's first step.
        class AcceptHandler : public Scaleform::GFx::FunctionHandler {
            void Call(const Params& params) override {
                if (g_run.steps.Active() && g_run.steps.waiting) g_run.steps.Accepted();
                auto confirm = menurefs::Get(RE::ExamineConfirmMenu::MENU_NAME);
                Value code;
                if (confirm && confirm->menuObj.GetMember("BGSCodeObj", &code) && code.HasMember(kNativeAccept))
                    code.Invoke(kNativeAccept, params.retVal, params.args, params.argCount);
            }
        };
        AcceptHandler g_accept;

        void Wrap(RE::IMenu& menu, const char* function, const char* native, Scaleform::GFx::FunctionHandler& handler) {
            Value code, existing;
            if (!menu.uiMovie || !menu.menuObj.GetMember("BGSCodeObj", &code) || !code.IsObject() || code.HasMember(native) ||
                !code.GetMember(function, &existing))
                return;
            Value replacement;
            menu.uiMovie->CreateFunction(&replacement, &handler);
            code.SetMember(native, existing);
            code.SetMember(function, replacement);
        }

        void Refresh(RE::ExamineMenu& menu) {
            const std::string_view name{menu.menuName.c_str()};
            if (QuickFree() || (Enabled() && name == kCooking)) Wrap(menu, "StartBuildConfirm", kNativeBuild, g_build);
            if (Enabled() && name == RE::ExamineMenu::MENU_NAME) Wrap(menu, "ScrapItem", kNativeScrap, g_scrap);
            if (!g_run.steps.Active() || name != g_run.bench) return;
            // A closed confirm stays in the menu table until its render shutdown ends, and a show before then re-runs kShow on
            // it: that frees its filterHolder but leaves it in shaderFXObjects (a crash in AppendShaderFXInfos). Wait it out.
            const bool open = static_cast<bool>(menurefs::Get(RE::ExamineConfirmMenu::MENU_NAME));
            if (g_run.steps.Frame(open, Runner::Clock::now(), [] { return StillValid(g_run); })) Call(menu, g_run.scrap ? kNativeScrap : kNativeBuild);
            if (!g_run.steps.Active()) spdlog::info("workbench quantity: run ended");
        }

        // The quantity picker, answered on release (the bench acts on Accept's key-up).
        class Picker final : public Client {
        public:
            void OnContextCreated(const fusionui::FrameContext& frame) override {
                fusionui::fo4::InitContext();
                fusionui::icons::Load(frame.d3d);
            }

            void Draw(const fusionui::FrameContext& frame) override {
                fusionui::icons::Load(frame.d3d);
                bool scrap{};
                {
                    std::lock_guard lock(g_mutex);
                    if (!g_shared.open) return;
                    if (g_shared.session != session_) {
                        session_ = g_shared.session;
                        quantity_ = g_shared.quantity;
                        held_.reset();
                        age_ = 0;
                    }
                    scrap = g_shared.scrap;
                }
                age_ += frame.deltaSeconds;
                const auto header = fusionhud::i18n::Text("$FusionHUD_SetQuantity", "Set Quantity");
                const auto accept = scrap ? fusionhud::i18n::Text("$FusionHUD_Scrap", "Scrap") : fusionhud::i18n::Text("$FusionHUD_Craft", "Craft");
                const auto cancel = fusionhud::i18n::Text("$FusionHUD_Cancel", "CANCEL");
                fusionui::fo4::BeginMenu("##fusionhud-workbench-quantity", 0.0F, fusionui::fo4::kFo76Stage);
                const auto result = fusionui::screens::Quantity({.header = header, .accept = accept.c_str(), .cancel = cancel.c_str(), .workbench = true}, quantity_,
                                                                fusionui::fo4::ReadNav());
                fusionui::fo4::EndMenu();
                if (!held_ && age_ >= messagebox::kArmSeconds && result.choice >= 0) held_ = result.choice == 0 ? quantity_.value : 0;
                const ImGuiKey kAnswerKeys[]{ImGuiKey_Enter, ImGuiKey_KeypadEnter, fusionui::fo4::AcceptKey(), ImGuiKey_GamepadFaceDown,
                                                 ImGuiKey_Escape, ImGuiKey_Tab, ImGuiKey_GamepadFaceRight, ImGuiKey_MouseLeft};
                if (!held_ || std::ranges::any_of(kAnswerKeys, [](ImGuiKey key) { return ImGui::IsKeyDown(key); })) return;
                const int count = *held_;
                held_.reset();
                {
                    std::lock_guard lock(g_mutex);
                    if (!g_shared.open || g_shared.session != session_) return;
                    g_shared.open = false;
                }
                fusionui::QueueGameTask([count] { Answer(count); });
            }

        private:
            std::uint64_t session_{};
            fusionui::core::inventory::Quantity quantity_;
            std::optional<int> held_;
            float age_{};
        };
        Picker g_picker;

        void Reset() {
            {
                std::lock_guard lock(g_mutex);
                g_shared.open = false;
            }
            fusionui::Close(g_picker);
            g_asking.reset();
            g_run = {};
        }

        class CloseWatch : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                if (!event.opening && workbenches::IsWorkbench(event.menuName)) Reset();
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        void OpenPending() {
            bool open{};
            {
                std::lock_guard lock(g_mutex);
                open = g_shared.open;
            }
            if (open && !fusionui::IsOpen(g_picker) && !fusionui::Open(g_picker)) {
                spdlog::warn("workbench quantity: FusionUI refused the picker; the bench acts once");
                auto asked = std::exchange(g_asking, std::nullopt);
                if (auto menu = asked ? Bench(asked->bench) : nullptr) Call(*menu, asked->scrap ? kNativeScrap : kNativeBuild);
                std::lock_guard lock(g_mutex);
                g_shared.open = false;
            } else if (!open && fusionui::IsOpen(g_picker)) fusionui::Close(g_picker);
        }

        void RefreshAll(RE::ExamineMenu& menu) {
            OpenPending();
            Refresh(menu);
        }
    }

    bool OnConfirmFrame(RE::IMenu& confirm) {
        if (!g_run.steps.Active() || !g_run.steps.waiting) return false;
        // The bench may not advance under its confirm, so the confirm's own frames say the step opened one.
        g_run.steps.Seen();
        if (g_run.steps.First() && !g_run.steps.quick) {
            Wrap(confirm, "onAcceptPress", kNativeAccept, g_accept);
            return false;
        }
        // Answered once the panel has filled in, as the player's own press would be.
        Value panel, question, text;
        if (g_run.steps.AutoAnswer() && confirm.menuObj.GetMember("Confirm_mc", &panel) && panel.GetMember("ConfirmQuestion_tf", &question) &&
            question.GetMember("text", &text) && text.IsString() && *text.GetString()) {
            Value code;
            if (confirm.menuObj.GetMember("BGSCodeObj", &code) && code.IsObject() && code.Invoke("onAcceptPress")) {
                // A free build skips the confirm, so it makes the confirm's accept sound itself.
                if (g_run.steps.quick) RE::UIUtils::PlayMenuSound("UIMenuOK");
                g_run.steps.Accepted();
            }
        }
        return true;
    }

    bool Answering() { return g_run.steps.AutoAnswer(); }

    std::string Subtitle() {
        if (!g_run.steps.Active() || !g_run.steps.First()) return {};
        return std::vformat(fusionhud::i18n::Text("$FusionHUD_QuantityTimes", "x {}"), std::make_format_args(g_run.steps.total));
    }

    void Install() {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) return;
        fusionui::Register(g_picker, {.name = "FusionHUDWorkbenchQuantity", .modal = true, .pausesGame = false, .padPointer = false});
        static CloseWatch watch;
        ui->RegisterSink<RE::MenuOpenCloseEvent>(&watch);
        workbenches::HookAdvance<RefreshAll>();
        spdlog::info("workbench quantity: hooked to the workbenches ([Workbench] bCraftQuantity)");
    }
}
