#include "pch.h"
#include "messagebox/MessageBoxMenu.h"
#include "messagebox/QuickConfirm.h"
#include "styles/common/MessageBox.h"
#include "fusionframework/Translations.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "fusionui/fo4/MenuRefs.h"
#include "fusionui/fo4/Style.h"
#include "hud/Client.h"
#include "hud/Settings.h"

#include <mutex>
#include <optional>

namespace fusionhud::messagebox {
    namespace {
        using Value = Scaleform::GFx::Value;
        using Advance = void (*)(RE::IMenu*, float, std::uint64_t);
        namespace menurefs = fusionui::fo4::menurefs;
        constexpr std::string_view kMenu = "MessageBoxMenu";

        REL::Relocation<Advance> g_advance;

        struct Shared {
            PendingPress pending;  // a new session per message (the menu stays open while the engine queues the next one)
            View view;
        };
        std::mutex g_mutex;
        Shared g_shared;

        // Main thread only.
        RE::IMenu* g_menu{};
        bool g_skip{};
        bool g_hidden{};
        double g_alpha = 1.0;
        std::vector<double> g_childAlphas;
        std::vector<int> g_indices;  // buttonIndex per shown button
        View g_last;
        Opener g_opener;
        bool g_native{};
        int g_emptyFrames{};
        bool g_filled{};  // the box had buttons this session; none again means it is closing
        const void* g_quickSeen{};  // the last message [MessageBoxes] bQuickConfirm looked at
        bool g_quickAnswered{};     // and said yes to
        // Frames the stock movie may take to fill in while it stays hidden; one that never fills in is shown so it can be answered.
        constexpr int kFillFrames = 30;

        bool Enabled() { return settings::Effective()->GetBool("MessageBoxes", "bEnabled", true); }

        View Read(const Value& menuObj, std::vector<int>& indices) {
            View view;
            Value body, field, buttons;
            // The field's htmlText keeps the engine's button glyphs, which bodyText (Body_tf.text) flattens to bare letters.
            if (menuObj.GetMember("Body_tf", &field) && field.IsDisplayObject() && field.GetMember("htmlText", &body) && body.IsString())
                view.body = CleanBody(TextFromHtml(body.GetString(), true, true));
            else if (menuObj.GetMember("bodyText", &body) && body.IsString()) view.body = CleanBody(body.GetString());
            indices.clear();
            if (menuObj.GetMember("buttonArray", &buttons) && buttons.IsArray()) {
                for (std::uint32_t i = 0; i < buttons.GetArraySize(); ++i) {
                    Value entry, text, index;
                    if (!buttons.GetElement(i, &entry) || !entry.IsObject()) continue;
                    entry.GetMember("text", &text);
                    entry.GetMember("buttonIndex", &index);
                    view.buttons.emplace_back(text.IsString() ? ButtonLabel(fusionframework::translations::Translate(text.GetString())) : "");
                    indices.push_back(index.IsInt() ? index.GetInt() : index.IsUInt() ? static_cast<int>(index.GetUInt()) : index.IsNumber() ? static_cast<int>(index.GetNumber()) : static_cast<int>(i));
                }
            }
            return view;
        }

        void SetStockShown(RE::IMenu& menu, bool shown) {
            if (!menu.menuObj.IsObject() || shown != g_hidden) return;
            if (!shown) {
                Value alpha;
                g_alpha = menu.menuObj.GetMember("alpha", &alpha) && alpha.IsNumber() ? alpha.GetNumber() : 1.0;
            }
            // Not 0: NEC drops every press on its box until it reads the menu as visible with alpha above 0.
            menu.menuObj.SetMember("alpha", Value{shown ? g_alpha : 0.001});
            // Its clips at 0 all the same: one drawn at any alpha brings the engine's shaded background back at full strength.
            Value count;
            if (!shown) g_childAlphas.clear();
            // AS3 numChildren is an int: it arrives as kInt, not kNumber.
            const int children = !menu.menuObj.GetMember("numChildren", &count) ? 0 : count.IsInt() ? count.GetInt() : count.IsNumber() ? static_cast<int>(count.GetNumber()) : 0;
            for (int i = 0; i < children; ++i) {
                Value child, index{i}, alpha;
                if (!menu.menuObj.Invoke("getChildAt", &child, &index, 1) || !child.IsDisplayObject()) continue;
                if (!shown) g_childAlphas.push_back(child.GetMember("alpha", &alpha) && alpha.IsNumber() ? alpha.GetNumber() : 1.0);
                const auto saved = static_cast<std::size_t>(i) < g_childAlphas.size() ? g_childAlphas[static_cast<std::size_t>(i)] : 1.0;
                child.SetMember("alpha", Value{shown ? saved : 0.0});
            }
            menu.menuObj.SetMember("mouseChildren", Value{shown});
            g_hidden = !shown;
        }

        class Box final : public Client {
        public:
            void OnContextCreated(const fusionui::FrameContext& frame) override {
                fusionui::fo4::InitContext();
                fusionui::icons::Load(frame.d3d);
            }

            void Draw(const fusionui::FrameContext& frame) override {
                fusionui::DrawsHud();
                fusionui::icons::Load(frame.d3d);
                View view;
                const bool keyDown = AnswerKeyDown();
                {
                    std::lock_guard lock(g_mutex);
                    if (answer_.Show(g_shared.pending.session, keyDown)) {
                        selected_ = 0;
                        held_ = -1;
                    }
                    view = g_shared.view;
                }
                fusionui::fo4::BeginMenu("##fusionhud-message-box", 0.0F, fusionui::fo4::kFo76Stage);
                const int pressed = messagebox::Draw(view, selected_, answer_.Armed(keyDown), CancelButton(view.buttons));
                fusionui::fo4::EndMenu();
                if (pressed >= 0) {
                    held_ = pressed;
                    answer_.Press();
                }
                if (held_ < 0 || AnswerKeyDown()) return;
                std::lock_guard lock(g_mutex);
                g_shared.pending.Press(answer_.session, held_);
                held_ = -1;
            }

        private:
            Answer answer_;
            int held_{-1};
            int selected_{};
        };
        Box g_box;

        void Reset() {
            fusionui::Close(g_box);
            g_menu = nullptr;
            g_skip = false;
            g_hidden = false;
            g_indices.clear();
            g_last = {};
            g_opener = {};
            g_native = false;
            g_emptyFrames = 0;
            g_filled = false;
            g_quickSeen = nullptr;
            g_quickAnswered = false;
            std::lock_guard lock(g_mutex);
            g_shared.pending.Next();
        }

        // Yes, through the same BGSCodeObj press as the box's own button (the engine callbacks take button 0 as yes). The
        // movie keeps the answered message's buttons until the menu closes or shows the next, so it stays hidden till then.
        bool AnswerQuickly(RE::IMenu& menu) {
            const auto* message = static_cast<RE::MessageBoxMenu&>(menu).GetCurrentMessage();
            if (g_quickAnswered && (!message || message == g_quickSeen)) return true;
            if (!message || message == g_quickSeen) return false;
            g_quickSeen = message;
            Value code, yes{0};
            g_quickAnswered = quick::SkipsMessage(menu) && menu.menuObj.GetMember("BGSCodeObj", &code) && code.IsObject();
            if (!g_quickAnswered) return false;
            fusionui::Close(g_box);
            g_opener = {};
            g_native = false;
            SetStockShown(menu, false);
            code.Invoke("onButtonPress", nullptr, &yes, 1);
            // The press frees the message, and one the answer itself opens can take its address: it must not count as answered.
            if (static_cast<RE::MessageBoxMenu&>(menu).GetCurrentMessage() != message) g_quickSeen = nullptr;
            RE::UIUtils::PlayMenuSound("UIMenuOK");
            g_last = {};
            return true;
        }

        void Refresh(RE::IMenu& menu) {
            if (g_menu != &menu) {
                Reset();
                g_menu = &menu;
                g_skip = !Enabled();
            }
            if (!menu.menuObj.IsObject() || AnswerQuickly(menu)) return;
            if (g_skip) {
                // The stock box hid for a message answered quickly; the next one in the queue is the player's.
                if (static_cast<RE::MessageBoxMenu&>(menu).GetCurrentMessage()) SetStockShown(menu, true);
                return;
            }
            std::optional<int> press;
            {
                std::lock_guard lock(g_mutex);
                press = g_shared.pending.Take();
            }
            if (press) {
                Value code;
                if (*press < static_cast<int>(g_indices.size()) && menu.menuObj.GetMember("BGSCodeObj", &code) && code.IsObject()) {
                    Value index{g_indices[static_cast<std::size_t>(*press)]};
                    code.Invoke("onButtonPress", nullptr, &index, 1);
                    // A script may show the same message again; it still counts as a new one.
                    g_last = {};
                } else {
                    // An answer the engine can't take would leave a modal box nothing can close.
                    spdlog::warn("message box: button {} of {} can't reach the engine; closing the menu", *press, g_indices.size());
                    if (auto* queue = RE::UIMessageQueue::GetSingleton()) queue->AddMessage(kMenu, RE::UI_MESSAGE_TYPE::kHide);
                    return;
                }
            }
            std::vector<int> indices;
            auto view = Read(menu.menuObj, indices);
            if (view.body != g_last.body || view.buttons != g_last.buttons) {
                g_last = view;
                g_indices = std::move(indices);
                std::lock_guard lock(g_mutex);
                g_shared.pending.Next();
                g_shared.view = std::move(view);
            }
            // Nothing to answer yet (the movie fills in a frame or two after opening).
            const bool ready = !g_indices.empty();
            if (!ready || menurefs::IsOpen<RE::Console>()) {
                fusionui::Close(g_box);
                g_opener = {};
                g_native = false;
                SetStockShown(menu, menurefs::IsOpen<RE::Console>() || (!g_filled && ++g_emptyFrames > kFillFrames));
                return;
            }
            g_filled = true;
            // Hidden while ours opens too, so the stock box never flashes; another FusionUI window holding focus
            // leaves this one to the stock box.
            g_native = g_opener.Step(g_box) != Opener::State::Failed;
            SetStockShown(menu, !g_native);
        }

        class CloseWatch : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                // Any menu: the workbench confirm and the main / pause menu confirms draw this box too.
                if (event.opening) SetBodyScroll(settings::Effective()->GetBool("MessageBoxes", "bScrollBody", true));
                if (event.menuName != kMenu) return RE::BSEventNotifyControl::kContinue;
                Reset();
                // Hidden before the stock box's first frame draws; its first advance would be a frame late.
                if (const auto menu = event.opening ? menurefs::Get(kMenu) : nullptr) {
                    g_menu = menu.get();
                    g_skip = !Enabled();
                    if (!g_skip || quick::SkipsMessage(*menu)) SetStockShown(*menu, false);
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        void AdvanceMessageBox(RE::IMenu* menu, float delta, std::uint64_t time) {
            g_advance(menu, delta, time);
            Refresh(*menu);
        }
    }

    bool Showing() { return g_native; }

    void Install() {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) return;
        // The engine shows boxes over the title menu too (a save's missing content), where the stock one would sit
        // invisible under the title screen's art and still hold the input.
        // MessageBoxMenu sits above PauseMenu (kMessage depth), so the box shows over the pause menu as the stock one does.
        // padPointer off: once the right stick moved a cursor, A would click where it stands instead of pressing the button.
        fusionui::Register(g_box, {.name = "FusionHUDMessageBox", .modal = true, .pausesGame = false, .padPointer = false,
                                   .opensAtTitle = true, .showsOverPauseMenu = true});
        static CloseWatch watch;
        ui->RegisterSink<RE::MenuOpenCloseEvent>(&watch);
        REL::Relocation<std::uintptr_t> vtable{RE::VTABLE::MessageBoxMenu[0]};
        ArmAndWrite(vtable, 0x04, g_advance, AdvanceMessageBox);
        spdlog::info("message box: hooked to MessageBoxMenu ([MessageBoxes] bEnabled)");
    }
}
