#include "pch.h"
#include "lockterm/LockTerm.h"
#include "lockterm/Stock.h"
#include "styles/common/Lockpick.h"
#include "fusionframework/Translations.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "fusionui/fo4/Style.h"
#include "hud/ButtonBar.h"
#include "hud/Client.h"
#include "hud/Settings.h"

#include <array>
#include <mutex>

namespace fusionhud::lockterm {
    namespace stock {
        std::string Translated(std::string_view key) {
            auto text = fusionframework::translations::Translate(key);
            return text.empty() || text == key ? std::string(key.starts_with('$') ? key.substr(1) : key) : text;
        }
    }

    namespace {
        using Value = Scaleform::GFx::Value;
        using Advance = void (*)(RE::IMenu*, float, std::uint64_t);
        namespace menurefs = fusionui::fo4::menurefs;
        constexpr std::string_view kMenu = "LockpickingMenu";
        // LockpickingMenu_mc's 2D layer; the debug display stays as the game leaves it (hidden).
        constexpr std::array<const char*, 3> kStockClips{"LockLevelText", "NumLockpicksText", "ButtonHintBar_mc"};

        REL::Relocation<Advance> g_advance;
        std::mutex g_mutex;
        lockpick::View g_view;

        // AdvanceMovie's thread only.
        RE::IMenu* g_menu{};
        bool g_skip{};
        std::vector<Value> g_hidden;
        Opener g_opener;

        bool Enabled() { return settings::Effective()->GetBool("Lockpicking", "bEnabled", true); }

        bool Blocked() {
            return menurefs::IsOpen<RE::PauseMenu>() || menurefs::IsOpen<RE::Console>() || menurefs::IsOpen<RE::MessageBoxMenu>();
        }

        class Overlay final : public Client {
        public:
            void OnContextCreated(const fusionui::FrameContext& frame) override {
                fusionui::fo4::InitContext();
                fusionui::icons::Load(frame.d3d);
            }

            void Draw(const fusionui::FrameContext& frame) override {
                fusionui::icons::Load(frame.d3d);
                lockpick::View view;
                {
                    std::lock_guard lock(g_mutex);
                    view = g_view;
                }
                fusionui::fo4::BeginMenu("##fusionhud-lockpicking", 0.0F, fusionui::fo4::kFo76Stage);
                lockpick::Draw(view);
                fusionui::fo4::EndMenu();
            }
        };
        Overlay g_overlay;

        void HideStock(RE::IMenu& menu) {
            if (g_hidden.empty())
                for (const auto* name : kStockClips) {
                    auto clip = stock::Member(menu.menuObj, name);
                    if (!clip.IsDisplayObject() || !stock::Flag(clip, "visible", true)) continue;
                    clip.SetMember("visible", Value{false});
                    g_hidden.push_back(clip);
                }
            buttonbar::OwnHints(kMenu, true);
        }

        void ShowStock() {
            for (auto& clip : g_hidden) clip.SetMember("visible", Value{true});
            g_hidden.clear();
            buttonbar::OwnHints(kMenu, false);
        }

        void Reset() {
            fusionui::Close(g_overlay);
            ShowStock();
            g_menu = nullptr;
            g_skip = false;
            g_opener = {};
        }

        lockpick::View Read(const Value& menuObj) {
            lockpick::View view;
            view.levelText = stock::String(stock::Member(menuObj, "LockLevelText"), "text");
            view.picksText = stock::String(stock::Member(menuObj, "NumLockpicksText"), "text");
            view.level = LockLevel(view.levelText, stock::Translated("$Lock"));
            view.picks = ParsePicks(view.picksText);
            for (const auto& hint : stock::ButtonBarHints())
                if (hint.visible && !hint.label.empty()) {
                    view.exitLabel = stock::Shown(hint);
                    if (!hint.key.empty()) view.exitKey = hint.key;
                    break;
                }
            return view;
        }

        void Refresh(RE::IMenu& menu) {
            if (g_menu != &menu) {
                Reset();
                g_menu = &menu;
                g_skip = !Enabled() || !menu.menuObj.IsObject();
                if (!g_skip) spdlog::info("lockpicking: native read-out over {}", kMenu);
            }
            if (g_skip) return;
            auto view = Read(menu.menuObj);
            // SetLockInfo has not run yet (the 3D lock loads first): the stock lines are still empty.
            const bool ready = view.picks.count >= 0 || !view.levelText.empty();
            {
                std::lock_guard lock(g_mutex);
                g_view = std::move(view);
            }
            if (Blocked()) {
                fusionui::Close(g_overlay);
                g_opener = {};
                ShowStock();
                return;
            }
            HideStock(menu);
            if (!ready) return;
            if (g_opener.Step(g_overlay) == Opener::State::Failed) {
                spdlog::warn("lockpicking: FusionUI could not open the overlay; using the stock read-out");
                fusionui::Close(g_overlay);
                ShowStock();
                g_skip = true;
            }
        }

        class CloseWatch : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                if (!event.opening && event.menuName == kMenu) Reset();
                // The menu stops advancing under the pause menu and console, so Refresh's Blocked() never runs; it reopens after.
                if (event.opening && (event.menuName == RE::PauseMenu::MENU_NAME || event.menuName == RE::Console::MENU_NAME)) fusionui::Close(g_overlay), g_opener = {};
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        void AdvanceLockpicking(RE::IMenu* menu, float delta, std::uint64_t time) {
            g_advance(menu, delta, time);
            Refresh(*menu);
        }
    }

    void InstallLockpicking() {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) return;
        fusionui::Register(g_overlay, {.name = "FusionHUDLockpicking", .modal = false});
        static CloseWatch watch;
        ui->RegisterSink<RE::MenuOpenCloseEvent>(&watch);
        REL::Relocation<std::uintptr_t> vtable{RE::VTABLE::LockpickingMenu[0]};
        ArmAndWrite(vtable, 0x04, g_advance, AdvanceLockpicking);
        spdlog::info("lockpicking: hooked to LockpickingMenu ([Lockpicking] bEnabled)");
    }
}
