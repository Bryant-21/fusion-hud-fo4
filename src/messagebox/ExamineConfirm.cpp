#include "pch.h"
#include "hud/ButtonBar.h"
#include "messagebox/MessageBoxMenu.h"
#include "messagebox/QuickConfirm.h"
#include "messagebox/core/ConfirmPanel.h"
#include "styles/common/MessageBox.h"
#include "fusionframework/Translations.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "fusionui/fo4/MenuRefs.h"
#include "fusionui/fo4/Style.h"
#include "hud/Client.h"
#include "hud/Settings.h"
#include "inspect/WorkbenchQuantity.h"
#include "lockterm/Stock.h"
#include "lists/Parts.h"
#include "lists/ItemSorter.h"

#include <mutex>
#include <optional>

namespace fusionhud::messagebox {
    namespace {
        using Value = Scaleform::GFx::Value;
        using Advance = void (*)(RE::IMenu*, float, std::uint64_t);
        namespace menurefs = fusionui::fo4::menurefs;

        REL::Relocation<Advance> g_advance;

        struct Shared {
            std::uint64_t session{};
            View view;
            Panel panel;
            bool usePanel{};  // [Workbench] bConfirmPanel: the confirm panel instead of the message box
            bool cancellable{};
            std::optional<int> press;
        };
        std::mutex g_mutex;
        Shared g_shared;

        // Main thread only.
        RE::IMenu* g_menu{};
        bool g_skip{};
        bool g_hidden{};
        double g_alpha = 1.0;
        View g_last;
        Opener g_opener;
        bool g_native{};
        int g_emptyFrames{};
        bool g_filled{};  // the panel showed a question this session; empty again means it is closing
        enum class Quick { No, Waiting, Answered } g_quick{};  // [MessageBoxes] bQuickConfirm answers this confirm
        // Frames the stock movie may take to fill in while it stays hidden; one that never fills in is shown so it can be answered.
        constexpr int kFillFrames = 30;

        // Only workbenches open ExamineConfirmMenu, so FO4's own workbench menus keep its box too.
        bool Enabled() {
            const auto config = settings::Effective();
            return config->GetBool("MessageBoxes", "bEnabled", true) && !config->GetBool("Workbench", "bUseOriginalMenus", false);
        }
        bool PanelEnabled() { return settings::Effective()->GetBool("Workbench", "bConfirmPanel", true); }

        std::uint32_t Count(const Value& object, const char* name, std::uint32_t fallback) {
            Value value;
            if (!object.GetMember(name, &value)) return fallback;
            if (value.IsUInt()) return value.GetUInt();
            if (value.IsInt()) return static_cast<std::uint32_t>(std::max(0, value.GetInt()));
            return value.IsNumber() && value.GetNumber() >= 0 ? static_cast<std::uint32_t>(value.GetNumber()) : fallback;
        }

        std::string Text(const Value& object, const char* name) {
            Value value;
            return object.IsObject() && object.GetMember(name, &value) && value.IsString() ? value.GetString() : "";
        }

        template <class F>
        void ForEachChild(Value& clip, F&& visit) {
            if (!clip.IsDisplayObject()) return;
            // AS3 hands numChildren back as an int, which a Number-only read took for no children.
            for (std::uint32_t i = 0, count = Count(clip, "numChildren", 0); i < count; ++i) {
                Value child;
                const Value index{i};
                if (clip.Invoke("getChildAt", &child, &index, 1) && child.IsDisplayObject()) visit(child);
            }
        }

        // The panel's own bar: accept, then cancel unless the confirm has none (repair failure). The engine never redirects
        // this one to ButtonBarMenu, which keeps the workbench's hints while the confirm asks.
        std::vector<std::string> StockButtons(const Value& panel) {
            std::vector<std::string> labels;
            for (const auto& hint : lockterm::stock::Hints(lockterm::stock::Member(panel, "ButtonHintBar_mc")))
                if (auto text = hint.visible ? CleanBody(lockterm::stock::Shown(hint)) : std::string{}; !text.empty()) labels.push_back(std::move(text));
            return labels;
        }

        std::string Translated(std::string_view key) {
            auto text = fusionframework::translations::Translate(key);
            return text.empty() || text == key ? std::string(key.substr(1)) : text;
        }

        // The stock panel as message-box text (`view`) and as the confirm panel (`out`): ConfirmPanelComponentSourceEntry's
        // itemName / itemCount over ConfirmPanelComponentEntry's componentName / RequiredCount / InventoryCount.
        View Read(const Value& menuObj, bool& cancellable, Panel& out) {
            View view;
            out = {};
            Value panel, question;
            if (!menuObj.GetMember("Confirm_mc", &panel) || !panel.IsDisplayObject()) return view;
            panel.GetMember("ConfirmQuestion_tf", &question);
            std::vector<ConfirmSource> sources;
            ForEachChild(panel, [&](Value& child) {
                Value name;
                if (!child.GetMember("itemName", &name) || !name.IsString()) return;
                Value field;
                ConfirmSource source{child.GetMember("textField", &field) ? Text(field, "text") : name.GetString(), {}};
                fusionui::screens::ConfirmSource entry{.name = CleanBody(name.GetString()), .count = Count(child, "itemCount", 1)};
                ForEachChild(child, [&](Value& component) {
                    Value text;
                    if (!component.GetMember("componentName", &text) || !component.GetMember("textField", &field)) return;
                    source.components.push_back(Text(field, "text"));
                    entry.components.push_back({.name = text.IsString() ? CleanBody(text.GetString()) : CleanBody(Text(field, "text")),
                                                .need = Count(component, "componentRequiredCount", 1),
                                                .have = Count(component, "componentInventoryCount", fusionui::core::inventory::kUncounted)});
                });
                sources.push_back(std::move(source));
                out.sources.push_back(std::move(entry));
            });
            view.body = ConfirmBody(Text(question, "text"), sources);
            const auto code = lockterm::stock::Member(menuObj, "BGSCodeObj");
            const auto answers = Answers([&](std::string_view function) { return code.IsObject() && code.HasMember(function.data()); });
            view.buttons = ConfirmLabels(StockButtons(panel), answers, {Translated("$CONFIRM"), Translated("$CANCEL")});
            cancellable = view.buttons.size() > 1;
            out.question = SplitQuestion(Text(question, "text"));
            out.labels = PanelButtons(view.buttons, cancellable);
            return view;
        }

        // The favourite mark (FO4's Tag for Search, FavoritesManager) on a component, and the lock on a source the player
        // keeps a locked stack of (Fusion HUD's item locks), both matched by name as the panel lists them.
        // shortcut: a renamed item's custom name doesn't match its base name, so it shows no lock; match stacks by display
        // name if players ask.
        void Mark(Panel& panel) {
            auto* favorites = RE::FavoritesManager::GetSingleton();
            auto* data = RE::TESDataHandler::GetSingleton();
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto tagged = [&](std::string_view name) {
                if (!favorites || !data) return false;
                for (auto* component : data->GetFormArray<RE::BGSComponent>())
                    if (component && RE::TESFullName::GetFullName(*component) == name) return favorites->IsComponentFavorite(component);
                return false;
            };
            const auto locked = [&](std::string_view name) {
                if (!player || !player->inventoryList) return false;
                const RE::BSAutoReadLock lock{player->inventoryList->rwLock};
                for (auto& item : player->inventoryList->data) {
                    if (!item.object || RE::TESFullName::GetFullName(*item.object) != name) continue;
                    for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get())
                        if (stack->count && itemlocks::Locked(item.object, stack->extra.get())) return true;
                }
                return false;
            };
            for (auto& source : panel.sources) {
                const bool sourceLocked = locked(source.name);
                for (auto& component : source.components) {
                    component.favorite = tagged(component.name);
                    component.locked = sourceLocked;
                    component.name = itemsorter::Stripped(component.name);
                }
                source.name = itemsorter::Of(nullptr, source.name).name;
            }
        }

        void SetStockShown(RE::IMenu& menu, bool shown) {
            if (!menu.menuObj.IsObject() || shown != g_hidden) return;
            if (!shown) {
                Value alpha;
                g_alpha = menu.menuObj.GetMember("alpha", &alpha) && alpha.IsNumber() ? alpha.GetNumber() : 1.0;
            }
            menu.menuObj.SetMember("alpha", Value{shown ? g_alpha : 0.0});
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
                fusionui::icons::Load(frame.d3d);
                View view;
                bool cancellable{}, usePanel{};
                const bool keyDown = AnswerKeyDown();
                {
                    std::lock_guard lock(g_mutex);
                    if (answer_.Show(g_shared.session, keyDown)) {
                        selected_ = 0;
                        held_ = -1;
                    }
                    view = g_shared.view;
                    cancellable = g_shared.cancellable;
                    usePanel = g_shared.usePanel;
                    if (usePanel) panel_ = g_shared.panel;
                }
                const bool armed = answer_.Armed(keyDown);
                fusionui::fo4::BeginMenu("##fusionhud-examine-confirm", 0.0F, fusionui::fo4::kFo76Stage);
                int pressed = -1;
                if (usePanel) {
                    const int press = PressIndex(fusionui::screens::ConfirmPanel(PanelModal(panel_), selected_, fusionui::fo4::ReadNav()));
                    if (armed) pressed = press;
                } else pressed = messagebox::Draw(view, selected_, armed, cancellable ? 1 : -1);
                fusionui::fo4::EndMenu();
                if (pressed >= 0) {
                    held_ = pressed;
                    answer_.Press();
                }
                if (held_ < 0 || AnswerKeyDown()) return;
                std::lock_guard lock(g_mutex);
                if (g_shared.session == answer_.session) g_shared.press = held_;
                held_ = -1;
            }

        private:
            Answer answer_;
            int held_{-1};
            int selected_{};
            Panel panel_;
        };
        Box g_box;

        void Reset() {
            fusionui::Close(g_box);
            g_menu = nullptr;
            g_skip = false;
            g_hidden = false;
            g_last = {};
            g_opener = {};
            g_native = false;
            g_emptyFrames = 0;
            g_filled = false;
            g_quick = Quick::No;
            // A press left from the last confirm would answer the next one.
            std::lock_guard lock(g_mutex);
            ++g_shared.session;
            g_shared.press.reset();
        }

        // Answered once the panel has filled in, as the player's own press would be (the quantity run's quick free build
        // does the same), and kept hidden until it closes. One that never fills in is left to the player.
        bool AnswerQuickly(RE::IMenu& menu) {
            if (g_quick == Quick::No) return false;
            if (g_quick == Quick::Waiting && ++g_emptyFrames > kFillFrames) {
                g_quick = Quick::No;
                g_emptyFrames = 0;
                if (g_skip) SetStockShown(menu, true);
                return false;
            }
            fusionui::Close(g_box);
            g_opener = {};
            g_native = false;
            buttonbar::OwnHints(RE::ExamineConfirmMenu::MENU_NAME, false);
            SetStockShown(menu, false);
            Value panel, question, text, code;
            if (g_quick == Quick::Waiting && menu.menuObj.GetMember("Confirm_mc", &panel) && panel.GetMember("ConfirmQuestion_tf", &question) && question.GetMember("text", &text) &&
                text.IsString() && *text.GetString() && menu.menuObj.GetMember("BGSCodeObj", &code) && code.IsObject() && code.Invoke("onAcceptPress")) {
                g_quick = Quick::Answered;
                RE::UIUtils::PlayMenuSound("UIMenuOK");
            }
            return true;
        }

        void Refresh(RE::IMenu& menu) {
            if (g_menu != &menu) {
                Reset();
                g_menu = &menu;
                g_skip = !Enabled();
            }
            if (!menu.menuObj.IsObject()) return;
            // A craft / scrap quantity run answers the confirms after the first itself (inspect/WorkbenchQuantity.h).
            if (inspect::quantity::OnConfirmFrame(menu)) {
                fusionui::Close(g_box);
                g_opener = {};
                g_native = false;
                buttonbar::OwnHints(RE::ExamineConfirmMenu::MENU_NAME, false);
                SetStockShown(menu, false);
                return;
            }
            if (AnswerQuickly(menu) || g_skip) return;
            std::optional<int> press;
            {
                std::lock_guard lock(g_mutex);
                press = std::exchange(g_shared.press, std::nullopt);
            }
            Value code;
            if (const auto function = press ? PressFunction(*press) : std::string_view{};
                !function.empty() && menu.menuObj.GetMember("BGSCodeObj", &code) && code.IsObject() && code.HasMember(function.data()))
                code.Invoke(function.data());
            bool cancellable{};
            Panel panel;
            auto view = Read(menu.menuObj, cancellable, panel);
            if (view.body != g_last.body || view.buttons != g_last.buttons) {
                g_last = view;
                const bool usePanel = PanelEnabled();
                if (usePanel) {
                    Mark(panel);
                    if (panel.question.subtitle.empty()) panel.question.subtitle = inspect::quantity::Subtitle();
                }
                std::lock_guard lock(g_mutex);
                ++g_shared.session;
                g_shared.view = std::move(view);
                g_shared.panel = std::move(panel);
                g_shared.usePanel = usePanel;
                g_shared.cancellable = cancellable;
                g_shared.press.reset();
            }
            // The panel fills in a frame after opening.
            if (g_last.body.empty() || menurefs::IsOpen<RE::Console>()) {
                fusionui::Close(g_box);
                g_opener = {};
                g_native = false;
                buttonbar::OwnHints(RE::ExamineConfirmMenu::MENU_NAME, false);
                SetStockShown(menu, menurefs::IsOpen<RE::Console>() || (!g_filled && ++g_emptyFrames > kFillFrames));
                return;
            }
            g_filled = true;
            // While the open is queued the stock panel stays hidden too, so the workbench never flashes vanilla; another
            // FusionUI window holding focus leaves this confirm to the stock panel.
            g_native = g_opener.Step(g_box) != Opener::State::Failed;
            // The workbench's hints step aside while the box asks.
            buttonbar::OwnHints(RE::ExamineConfirmMenu::MENU_NAME, g_native);
            SetStockShown(menu, !g_native);
        }

        class CloseWatch : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                if (event.menuName != RE::ExamineConfirmMenu::MENU_NAME) return RE::BSEventNotifyControl::kContinue;
                Reset();
                // Hidden before the stock panel's first frame draws; its first advance would be a frame late.
                if (const auto menu = event.opening ? menurefs::Get(RE::ExamineConfirmMenu::MENU_NAME) : nullptr) {
                    g_menu = menu.get();
                    g_skip = !Enabled();
                    g_quick = quick::SkipsExamineConfirm() ? Quick::Waiting : Quick::No;
                    if (!g_skip || g_quick != Quick::No || inspect::quantity::Answering()) SetStockShown(*menu, false);
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        void AdvanceConfirm(RE::IMenu* menu, float delta, std::uint64_t time) {
            g_advance(menu, delta, time);
            Refresh(*menu);
        }
    }

    // The stock panel stays hidden while the confirm opens, fills in, is answered and closes; the box itself comes and goes
    // in those frames, and a list that checked it would drop out for a frame on every craft.
    bool ExamineConfirmShowing() { return g_native || g_hidden; }

    void InstallExamineConfirm() {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) return;
        fusionui::Register(g_box, {.name = "FusionHUDExamineConfirm", .modal = true, .pausesGame = false, .padPointer = false});
        static CloseWatch watch;
        ui->RegisterSink<RE::MenuOpenCloseEvent>(&watch);
        REL::Relocation<std::uintptr_t> vtable{RE::VTABLE::ExamineConfirmMenu[0]};
        ArmAndWrite(vtable, 0x04, g_advance, AdvanceConfirm);
        spdlog::info("examine confirm: hooked to ExamineConfirmMenu ([MessageBoxes] bEnabled)");
    }
}
