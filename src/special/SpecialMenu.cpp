#include "pch.h"
#include "special/SpecialMenu.h"
#include "styles/common/Special.h"
#include "inspect/GameCursor.h"
#include "lockterm/Stock.h"
#include "messagebox/MessageBoxMenu.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "fusionui/fo4/MenuRefs.h"
#include "fusionui/fo4/Style.h"
#include "hud/Client.h"
#include "hud/Settings.h"

#include <map>
#include <mutex>
#include <optional>

namespace fusionhud::special {
    namespace {
        using Value = Scaleform::GFx::Value;
        using Advance = void (*)(RE::IMenu*, float, std::uint64_t);
        namespace menurefs = fusionui::fo4::menurefs;
        namespace stock = lockterm::stock;
        namespace cursor = inspect::cursor;
        constexpr std::string_view kMenu = "SPECIALMenu";
        // The stock clips that stay shown: the Vault Boy, tinted to the ink, and the hint bar (redirected to ButtonBarMenu,
        // which FusionHUD mirrors). The rest goes to alpha 0; List_mc keeps the input there, since Flash still hit-tests
        // its rows and arrows.
        constexpr std::array<std::string_view, 2> kKept{"VBHolder_mc", "ButtonHintBar_mc"};

        REL::Relocation<Advance> g_advance;

        std::mutex g_mutex;
        View g_view;
        std::uint64_t g_revision{};
        std::atomic<ImU32> g_ink{};  // the ink the screen last drew with (render thread); the movie takes it on its advance

        std::atomic_int g_press{-1};  // PressOffName's row, until the menu's next advance

        // Main thread only.
        RE::IMenu* g_menu{};
        bool g_skip{};
        std::map<std::string, double, std::less<>> g_alphas;  // each hidden stock clip's own alpha, for Restore
        ImU32 g_tinted{};

        bool Enabled() { return settings::Effective()->GetBool("SpecialMenu", "bEnabled", true); }

        class Overlay final : public Client {
        public:
            void OnContextCreated(const fusionui::FrameContext& frame) override {
                fusionui::fo4::InitContext();
                fusionui::icons::Load(frame.d3d);
            }

            void Draw(const fusionui::FrameContext& frame) override {
                {
                    std::lock_guard lock(g_mutex);
                    if (g_revision != revision_) {
                        local_ = g_view;
                        revision_ = g_revision;
                    }
                }
                time_ += frame.deltaSeconds;
                local_.time = time_;
                fusionui::fo4::BeginMenu("##fusionhud-special", 0.0F, fusionui::fo4::kFo76Stage);
                g_ink = fusionui::fo76::theme::MenuInk() | IM_COL32_A_MASK;
                special::Draw(local_);
                if (const auto row = PressOffName(local_)) g_press = *row;
                fusionui::fo4::EndMenu();
                cursor::Draw(frame);
            }

        private:
            View local_;
            std::uint64_t revision_{};
            float time_{};
        };
        Overlay g_overlay;

        std::optional<Row> Bounds(Value clip, Value root) {
            Value bounds;
            if (!clip.IsDisplayObject() || !clip.Invoke("getBounds", &bounds, &root, 1) || !bounds.IsObject()) return std::nullopt;
            Row row{.x = static_cast<float>(stock::Number(bounds, "x")), .y = static_cast<float>(stock::Number(bounds, "y")),
                    .width = static_cast<float>(stock::Number(bounds, "width")), .height = static_cast<float>(stock::Number(bounds, "height"))};
            return row.width > 0 && row.height > 0 ? std::optional{row} : std::nullopt;
        }

        // SPECIALMenu.as: List_mc's entryList holds the name ({text}) and the seven stats ({text, value, description}), each
        // shown by its row clip; PointCounter_tf and Description_tf follow the selection.
        std::optional<View> Read(RE::IMenu& menu) {
            Value root, entries;
            auto list = stock::Member(menu.menuObj, "List_mc");
            if (!menu.uiMovie || !menu.uiMovie->GetVariable(&root, "root") || !list.IsDisplayObject() ||
                !list.GetMember("entryList", &entries) || !entries.IsArray() || entries.GetArraySize() < kRows)
                return std::nullopt;
            View view;
            view.caption = stock::String(stock::Member(menu.menuObj, "Caption_tf"), "text");
            view.description = stock::String(stock::Member(menu.menuObj, "Description_tf"), "text");
            view.points = Points(stock::String(stock::Member(menu.menuObj, "PointCounter_tf"), "text")).value_or(0);
            view.selected = static_cast<int>(stock::Number(list, "selectedIndex", -1));
            for (std::uint32_t i = 0; i < kRows; ++i) {
                Value entry, clip;
                const Value index{i};
                if (!entries.GetElement(i, &entry) || !list.Invoke("GetClipByIndex", &clip, &index, 1)) return std::nullopt;
                auto box = Bounds(stock::Member(clip, "border"), root);
                if (!box) return std::nullopt;
                box->label = stock::String(entry, "text");
                box->value = static_cast<int>(stock::Number(entry, "value"));
                if (i == 0) {
                    view.nameLabel = stock::String(stock::Member(clip, "Name_tf"), "text");
                    // StartEditText makes the name's field an input field; what is typed shows only there.
                    const auto field = stock::Member(clip, "textField");
                    view.editing = stock::String(field, "type") == "input";
                    if (view.editing) box->label = stock::String(field, "text");
                }
                view.rows[i] = std::move(*box);
            }
            return view;
        }

        // The stock movie draws in the gameplay HUD colour (the constructor's CreateAndSetFiltersToHUD); its Vault Boy takes
        // the screen's ink instead, and 0 gives it back.
        void Tint(RE::IMenu& menu, ImU32 ink) {
            auto& holder = static_cast<RE::GameMenuBase&>(menu).filterHolder;
            if (!holder || ink == g_tinted) return;
            if (ink) holder->CreateAndSetFiltersToColor({(ink & 0xFF) / 255.0F, (ink >> 8 & 0xFF) / 255.0F, (ink >> 16 & 0xFF) / 255.0F}, 1.0F);
            else holder->CreateAndSetFiltersToHUD(RE::HUDColorTypes::kGameplayHUDColor, 1.0F);
            g_tinted = ink;
        }

        void Hide(RE::IMenu& menu) {
            stock::ForEachChild(menu.menuObj, [](Value& child) {
                const auto name = stock::String(child, "name");
                if (std::ranges::find(kKept, name) != kKept.end()) return;
                g_alphas.try_emplace(name, stock::Number(child, "alpha", 1.0));
                child.SetMember("alpha", Value{0.0});
            });
        }

        void Restore(RE::IMenu* menu) {
            fusionui::Close(g_overlay);
            cursor::Cover(cursor::kSpecial, false);
            if (menu && !g_alphas.empty())
                stock::ForEachChild(menu->menuObj, [](Value& child) {
                    if (const auto was = g_alphas.find(stock::String(child, "name")); was != g_alphas.end()) child.SetMember("alpha", Value{was->second});
                });
            if (menu) Tint(*menu, 0);
            g_alphas.clear();
        }

        bool Blocked() {
            // FusionHUD's own message box (the reset confirm) draws over the screen; only a stock one would sit under it.
            return menurefs::IsOpen<RE::PauseMenu>() || menurefs::IsOpen<RE::Console>() ||
                   (menurefs::IsOpen<RE::MessageBoxMenu>() && !messagebox::Showing());
        }

        void Refresh(RE::IMenu& menu) {
            if (g_menu != &menu) {
                g_menu = &menu;
                g_skip = !Enabled();
            }
            if (g_skip || !menu.menuObj.IsObject()) return;
            auto view = Blocked() ? std::nullopt : Read(menu);
            const int press = g_press.exchange(-1);
            if (!view) return Restore(&menu);
            if (press >= 0 && view->editing) {
                // A virtual keyboard result that changes nothing ends the edit as Enter does, keeping the typed name; unlike
                // Enter it works after the field has lost the focus.
                const std::array args{Value{""}, Value{false}};
                menu.menuObj.Invoke("onVirtualKeyboardResult", nullptr, args.data(), args.size());
                if (press > 0) stock::Member(menu.menuObj, "List_mc").SetMember("selectedIndex", Value{press});
            }
            {
                std::lock_guard lock(g_mutex);
                g_view = std::move(*view);
                ++g_revision;
            }
            if (!fusionui::IsOpen(g_overlay) && !fusionui::Open(g_overlay)) {
                spdlog::warn("SPECIAL menu: FusionUI overlay unavailable; using the stock menu");
                return Restore(&menu);
            }
            Hide(menu);
            Tint(menu, g_ink.load());
            cursor::Cover(cursor::kSpecial, true);
        }

        void AdvanceSpecial(RE::IMenu* menu, float delta, std::uint64_t time) {
            g_advance(menu, delta, time);
            Refresh(*menu);
        }

        class CloseWatch : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                if (event.menuName == kMenu) {
                    // Closing: the menu is going, so nothing of it is restored.
                    Restore(nullptr);
                    g_menu = nullptr;
                    g_tinted = 0;
                }
                // The menu stops advancing under the pause menu and console; its next advance reopens the screen.
                if (event.opening && (event.menuName == RE::PauseMenu::MENU_NAME || event.menuName == RE::Console::MENU_NAME)) fusionui::Close(g_overlay);
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    void Install() {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) return;
        fusionui::Register(g_overlay, {.name = "FusionHUDSpecialMenu", .modal = false});
        static CloseWatch watch;
        ui->RegisterSink<RE::MenuOpenCloseEvent>(&watch);
        REL::Relocation<std::uintptr_t> vtable{RE::VTABLE::SPECIALMenu[0]};
        ArmAndWrite(vtable, 0x04, g_advance, AdvanceSpecial);
        spdlog::info("SPECIAL menu: hooked to SPECIALMenu ([SpecialMenu] bEnabled)");
    }
}
