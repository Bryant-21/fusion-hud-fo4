#include "pch.h"
#include "hud/ButtonBar.h"
#include "messagebox/MessageBoxMenu.h"
#include "dialogue/DialogueMenu.h"
#include "styles/common/MessageBox.h"
#include "inspect/GameCursor.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "fusionui/fo4/MenuRefs.h"
#include "fusionui/fo4/Style.h"
#include "hud/Client.h"
#include "hud/Settings.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <mutex>

namespace fusionhud::messagebox {
    namespace {
        using Value = Scaleform::GFx::Value;
        using Advance = void (*)(RE::IMenu*, float, std::uint64_t);
        namespace menurefs = fusionui::fo4::menurefs;
        namespace cursor = inspect::cursor;
        constexpr std::string_view kMenu = "MultiActivateMenu";

        REL::Relocation<Advance> g_advance;

        struct Shared {
            std::vector<Choice> choices;
            std::array<Box, 4> boxes{};  // where each option last drew, from the render thread
            bool list{};    // dialogue::ListsFourOptions
            bool cursor{};  // the stock menu shows the dialogue cursor (bUseDialogueCursor)
        };
        std::mutex g_mutex;
        Shared g_shared;

        // Main thread only.
        RE::IMenu* g_menu{};
        bool g_skip{};
        bool g_hidden{};
        double g_alpha = 1.0;
        Opener g_opener;
        int g_emptyFrames{};
        // Frames the stock movie may take to fill in while it stays hidden; one that never fills in is shown so it can be answered.
        constexpr int kFillFrames = 30;

        bool Enabled() { return settings::Effective()->GetBool("MessageBoxes", "bEnabled", true); }

        bool Flag(const Value& object, const char* name) {
            Value value;
            return object.GetMember(name, &value) && value.IsBoolean() && value.GetBoolean();
        }

        double Number(const Value& object, const char* name) {
            Value value;
            return object.GetMember(name, &value) && value.IsNumber() ? value.GetNumber() : value.IsInt() ? value.GetInt() : 0.0;
        }

        // The stock hint takes the mouse, so it goes under ours. Size first: the place then follows from the next frame's box.
        void Match(Value& clip, const Choice& choice, const Box& box) {
            if (box.width <= 0 || choice.width < 4 || choice.height < 4) return;
            const auto set = [&](const char* member, double value) { clip.SetMember(member, Value{value}); };
            if (std::abs(choice.width - box.width) > 1 || std::abs(choice.height - box.height) > 1) {
                set("scaleX", std::clamp(Number(clip, "scaleX") * box.width / choice.width, 0.1, 10.0));
                set("scaleY", std::clamp(Number(clip, "scaleY") * box.height / choice.height, 0.1, 10.0));
            } else if (std::abs(choice.x - box.x) > 1 || std::abs(choice.y - box.y) > 1) {
                set("x", Number(clip, "x") + box.x - choice.x);
                set("y", Number(clip, "y") + box.y - choice.y);
            }
        }

        // The movie stays hidden (visible = false) until MultiActivateManager has sent all four buttons.
        std::vector<Choice> Read(const Value& menuObj, Value& root, const std::array<Box, 4>& boxes) {
            std::vector<Choice> choices;
            Value holder;
            if (!Flag(menuObj, "visible") || !menuObj.GetMember("FadeHolder_mc", &holder) || !holder.IsDisplayObject()) return choices;
            for (int i = 0; i < static_cast<int>(kMultiActivateClips.size()); ++i) {
                Value clip, inner, button, field, text, bounds;
                if (!holder.GetMember(kMultiActivateClips[static_cast<std::size_t>(i)].data(), &clip) || !clip.IsDisplayObject() ||
                    !clip.GetMember("Holder", &inner) || !inner.IsDisplayObject() || !inner.GetMember("Button_mc", &button) ||
                    !button.IsDisplayObject() || !Flag(button, "visible") || !button.GetMember("textField_tf", &field) ||
                    !field.GetMember("text", &text) || !text.IsString())
                    continue;
                auto label = CleanBody(text.GetString());
                if (label.empty() || !button.Invoke("getBounds", &bounds, &root, 1) || !bounds.IsObject()) continue;
                choices.push_back({.button = i,
                                   .label = std::move(label),
                                   .enabled = !Flag(button, "ButtonDisabled"),
                                   .pressed = Flag(button, "bButtonPressed") || Flag(button, "bMouseOver"),
                                   .x = static_cast<float>(Number(bounds, "x")),
                                   .y = static_cast<float>(Number(bounds, "y")),
                                   .width = static_cast<float>(Number(bounds, "width")),
                                   .height = static_cast<float>(Number(bounds, "height"))});
                Match(clip, choices.back(), boxes[static_cast<std::size_t>(i)]);
            }
            return choices;
        }

        // Alpha only: at alpha 0 Flash still hit-tests the hints, so the dialogue cursor's clicks land on the stock ones
        // under ours.
        void SetStockShown(RE::IMenu& menu, bool shown) {
            if (!menu.menuObj.IsObject() || shown != g_hidden) return;
            if (!shown) {
                Value alpha;
                g_alpha = menu.menuObj.GetMember("alpha", &alpha) && alpha.IsNumber() ? alpha.GetNumber() : 1.0;
            }
            menu.menuObj.SetMember("alpha", Value{shown ? g_alpha : 0.0});
            g_hidden = !shown;
        }

        class Overlay final : public Client {
        public:
            void OnContextCreated(const fusionui::FrameContext& frame) override {
                fusionui::fo4::InitContext();
                fusionui::icons::Load(frame.d3d);
            }

            void Draw(const fusionui::FrameContext& frame) override {
                fusionui::DrawsHud();
                fusionui::icons::Load(frame.d3d);
                Shared shared;
                {
                    std::lock_guard lock(g_mutex);
                    shared = g_shared;
                }
                fusionui::fo4::BeginMenu("##fusionhud-multi-activate", 0.0F, fusionui::fo4::kFo76Stage);
                const auto boxes = DrawChoices(shared.choices, fusionui::common::ActiveDevice() == FUSIONUI_DEVICE_GAMEPAD, shared.list);
                fusionui::fo4::EndMenu();
                {
                    std::lock_guard lock(g_mutex);
                    g_shared.boxes = boxes;
                }
                if (shared.cursor) cursor::Draw(frame);
            }
        };
        Overlay g_overlay;

        void Reset() {
            fusionui::Close(g_overlay);
            cursor::Cover(cursor::kMultiActivate, false);
            g_menu = nullptr;
            g_skip = false;
            g_hidden = false;
            g_opener = {};
            g_emptyFrames = 0;
            std::lock_guard lock(g_mutex);
            g_shared = {};
        }

        void Refresh(RE::IMenu& menu) {
            if (g_menu != &menu) {
                Reset();
                g_menu = &menu;
                g_skip = !Enabled();
            }
            if (g_skip || !menu.menuObj.IsObject()) return;
            Value root;
            std::array<Box, 4> boxes;
            {
                std::lock_guard lock(g_mutex);
                boxes = g_shared.boxes;
            }
            auto choices = menu.uiMovie && menu.uiMovie->GetVariable(&root, "root") ? Read(menu.menuObj, root, boxes) : std::vector<Choice>{};
            const bool usesCursor = menu.menuFlags.all(RE::UI_MENU_FLAGS::kUpdateUsesCursor);
            const bool ready = !choices.empty();
            {
                std::lock_guard lock(g_mutex);
                g_shared.choices = std::move(choices);
                g_shared.list = dialogue::ListsFourOptions();
                g_shared.cursor = usesCursor;
            }
            const bool console = menurefs::IsOpen<RE::Console>();
            bool native = false, filling = false;
            if (ready && !console) {
                // Hidden while ours opens too, so the stock hints never flash.
                native = g_opener.Step(g_overlay) != Opener::State::Failed;
                g_emptyFrames = 0;
            } else {
                fusionui::Close(g_overlay);
                g_opener = {};
                filling = !ready && !console && ++g_emptyFrames <= kFillFrames;
            }
            // CursorMenu re-shows its arrow, so ours covers it every frame. FusionUI hides the overlay, and its arrow,
            // under the pause menu (FO4 opens it over the box on alt-tab), so the game's arrow is left for that menu.
            cursor::Cover(cursor::kMultiActivate, native && usesCursor && !menurefs::IsOpen<RE::PauseMenu>());
            buttonbar::OwnHints(kMenu, native);
            SetStockShown(menu, !native && !filling);
        }

        class CloseWatch : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                if (!event.opening && event.menuName == kMenu) Reset();
                // The box may stop advancing under the pause menu and console, so the cover is dropped here too.
                if (event.opening && (event.menuName == RE::PauseMenu::MENU_NAME || event.menuName == RE::Console::MENU_NAME))
                    cursor::Cover(cursor::kMultiActivate, false);
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        void AdvanceMultiActivate(RE::IMenu* menu, float delta, std::uint64_t time) {
            g_advance(menu, delta, time);
            Refresh(*menu);
        }
    }

    void InstallMultiActivate() {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) return;
        fusionui::Register(g_overlay, {.name = "FusionHUDMultiActivate", .modal = false});
        static CloseWatch watch;
        ui->RegisterSink<RE::MenuOpenCloseEvent>(&watch);
        REL::Relocation<std::uintptr_t> vtable{RE::VTABLE::MultiActivateMenu[0]};
        ArmAndWrite(vtable, 0x04, g_advance, AdvanceMultiActivate);
        spdlog::info("multi-activate: hooked to MultiActivateMenu ([MessageBoxes] bEnabled)");
    }
}
