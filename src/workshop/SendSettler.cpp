#include "pch.h"
#include "workshop/SendSettler.h"
#include "fusionui/Icons.h"
#include "fusionui/fo4/MenuRefs.h"
#include "fusionui/fo4/Style.h"
#include "hud/ButtonBar.h"
#include "hud/Client.h"
#include "hud/Settings.h"
#include "lockterm/Stock.h"
#include "styles/common/MessageBox.h"
#include "styles/common/SendSettler.h"

#include <mutex>
#include <optional>

namespace fusionhud::sendsettler {
    namespace {
        using Value = Scaleform::GFx::Value;
        using Advance = void (*)(RE::IMenu*, float, std::uint64_t);
        namespace menurefs = fusionui::fo4::menurefs;
        namespace stock = lockterm::stock;
        constexpr const char* kMenu = "Workshop_CaravanMenu";

        REL::Relocation<Advance> g_advance;

        struct Shared {
            messagebox::PendingPress pending;
            View view;
        };
        std::mutex g_mutex;
        Shared g_shared;

        // Main thread only.
        RE::IMenu* g_menu{};
        bool g_skip{};      // this open stays the stock menu's
        bool g_answered{};  // the script has its answer: a second one would resume it twice
        bool g_hidden{};
        double g_alpha = 1.0;
        std::optional<bool> g_asking;
        Opener g_opener;

        bool Enabled() { return settings::Effective()->GetBool("Workshop", "bEnabled", true); }

        bool Blocked() {
            return menurefs::IsOpen<RE::PauseMenu>() || menurefs::IsOpen<RE::Console>() || menurefs::IsOpen<RE::MessageBoxMenu>();
        }

        View Read(const Value& menuObj, const Value& list, bool asking) {
            View view{.title = messagebox::CleanBody(stock::FieldText(menuObj, "Header_tf"))};
            const auto entries = stock::Member(list, "entryList");
            if (entries.IsArray())
                for (std::uint32_t i = 0; i < entries.GetArraySize(); ++i) {
                    Value entry;
                    entries.GetElement(i, &entry);
                    view.rows.push_back({stock::String(entry, "text"), !stock::Flag(entry, "disabled")});
                }
            view.selected = std::clamp(static_cast<int>(stock::Number(list, "selectedIndex")), 0, std::max(0, static_cast<int>(view.rows.size()) - 1));
            if (asking && !view.rows.empty()) {
                // The stock list stays in view above its question, which may not name the settlement.
                const auto& name = view.rows[static_cast<std::size_t>(view.selected)].name;
                view.question = messagebox::CleanBody(stock::FieldText(menuObj, "ConfirmMessage_tf"));
                if (!view.question.contains(name)) view.question = view.question.empty() ? name : name + "\n\n" + view.question;
            }
            return view;
        }

        void SetStockShown(RE::IMenu& menu, bool shown) {
            if (!menu.menuObj.IsObject() || shown != g_hidden) return;
            if (!shown) g_alpha = stock::Number(menu.menuObj, "alpha", 1.0);
            menu.menuObj.SetMember("alpha", Value{shown ? g_alpha : 0.0});
            menu.menuObj.SetMember("mouseChildren", Value{shown});
            g_hidden = !shown;
        }

        class Menu final : public Client {
        public:
            void OnContextCreated(const fusionui::FrameContext& frame) override {
                fusionui::fo4::InitContext();
                fusionui::icons::Load(frame.d3d);
            }

            void Draw(const fusionui::FrameContext& frame) override {
                fusionui::icons::Load(frame.d3d);
                View view;
                const bool keyDown = messagebox::AnswerKeyDown();
                {
                    std::lock_guard lock(g_mutex);
                    view = g_shared.view;
                    if (answer_.Show(g_shared.pending.session, keyDown)) {
                        selected_ = view.question.empty() ? view.selected : 0;
                        held_.reset();
                    }
                }
                fusionui::fo4::BeginMenu("##fusionhud-send-settler", 0.0F, fusionui::fo4::kFo76Stage);
                const auto pressed = sendsettler::Draw(view, selected_, answer_.Armed(keyDown));
                fusionui::fo4::EndMenu();
                if (pressed) {
                    held_ = pressed;
                    answer_.Press();
                }
                // The workshop under it acts on a key's release.
                if (!held_ || messagebox::AnswerKeyDown()) return;
                std::lock_guard lock(g_mutex);
                g_shared.pending.Press(answer_.session, *held_);
                held_.reset();
            }

        private:
            messagebox::Answer answer_;
            std::optional<int> held_;
            int selected_{};
        };
        Menu g_client;

        void Reset() {
            fusionui::Close(g_client);
            g_menu = nullptr;
            g_skip = g_answered = g_hidden = false;
            g_asking.reset();
            g_opener = {};
            std::lock_guard lock(g_mutex);
            g_shared.view = {};
            g_shared.pending.Next();
        }

        void Begin(RE::IMenu& menu) {
            Reset();
            g_menu = &menu;
            g_skip = !Enabled() || !stock::Member(menu.menuObj, "CaravanList_mc").IsDisplayObject();
            if (!g_skip) SetStockShown(menu, false);
        }

        void Refresh(RE::IMenu& menu) {
            if (g_menu != &menu) Begin(menu);
            if (g_skip || g_answered) return;
            auto& menuObj = menu.menuObj;
            auto list = stock::Member(menuObj, "CaravanList_mc");
            std::optional<int> press;
            {
                std::lock_guard lock(g_mutex);
                press = g_shared.pending.Take();
            }
            // The movie holds its list still while it asks; only then does its confirm answer the script.
            const auto asks = [&] { return stock::Flag(list, "disableInput"); };
            if (press) {
                const bool asked = asks();
                g_answered = asked ? *press == kConfirm : *press == kCancel;
                if (*press >= 0) list.SetMember("selectedIndex", Value{*press});
                menuObj.Invoke(*press == kCancel ? "OnCancelPress" : "OnConfirmPress");
                if (g_answered) return;
            }
            const bool asking = asks();
            auto view = Read(menuObj, list, asking);
            {
                std::lock_guard lock(g_mutex);
                g_shared.view = std::move(view);
                if (g_asking != asking) g_shared.pending.Next();
            }
            g_asking = asking;
            if (Blocked()) {
                fusionui::Close(g_client);
                g_opener = {};
                return;
            }
            const bool native = g_opener.Step(g_client) != Opener::State::Failed;
            buttonbar::OwnHints(kMenu, native);
            if (native) return;
            spdlog::warn("send settler: FusionUI could not open the menu; using the stock one");
            SetStockShown(menu, true);
            fusionui::Close(g_client);
            g_skip = true;
        }

        class CloseWatch : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                if (event.menuName == kMenu) {
                    // Hidden before the stock list's first frame draws; its first advance would be a frame late.
                    if (const auto menu = event.opening ? menurefs::Get(event.menuName) : nullptr) Begin(*menu);
                    else Reset();
                }
                // The menu stops advancing under the pause menu and console, so Refresh's Blocked() never runs; it reopens after.
                if (event.opening && (event.menuName == RE::PauseMenu::MENU_NAME || event.menuName == RE::Console::MENU_NAME)) fusionui::Close(g_client), g_opener = {};
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        void AdvanceCaravan(RE::IMenu* menu, float delta, std::uint64_t time) {
            g_advance(menu, delta, time);
            Refresh(*menu);
        }
    }

    bool Showing() { return fusionui::IsOpen(g_client); }

    void Install() {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) return;
        fusionui::Register(g_client, {.name = "FusionHUDSendSettler", .modal = true, .pausesGame = false, .padPointer = false});
        static CloseWatch watch;
        ui->RegisterSink<RE::MenuOpenCloseEvent>(&watch);
        REL::Relocation<std::uintptr_t> vtable{RE::VTABLE::Workshop_CaravanMenu[0]};
        ArmAndWrite(vtable, 0x04, g_advance, AdvanceCaravan);
        spdlog::info("send settler: hooked to Workshop_CaravanMenu ([Workshop] bEnabled)");
    }
}
