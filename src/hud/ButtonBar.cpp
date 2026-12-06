#include "pch.h"
#include "hud/ButtonBar.h"
#include "core/ContextualHud.h"
#include "core/HintBarMirror.h"
#include "core/StockNotices.h"
#include "fusionframework/Translations.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "fusionui/fo4/Hud.h"
#include "fusionui/fo4/MenuRefs.h"
#include "hud/Client.h"
#include "hud/Settings.h"
#include "hud/StatusHud.h"
#include "fusionui/fo4/Style.h"
#include "lockterm/Stock.h"
#include "styles/common/MenuParts.h"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <optional>
#include <set>

namespace fusionhud::buttonbar {
    namespace {
        using Value = Scaleform::GFx::Value;
        using Advance = void (*)(RE::IMenu*, float, std::uint64_t);
        namespace stock = lockterm::stock;
        namespace menurefs = fusionui::fo4::menurefs;
        constexpr std::string_view kMenu = "ButtonBarMenu";

        REL::Relocation<Advance> g_advance;
        std::mutex g_mutex;
        std::set<std::string, std::less<>> g_own;
        std::vector<hintbar::Hint> g_hints;
        std::optional<int> g_press;
        std::optional<int> g_pressExtra;
        std::vector<hintbar::ExtraHint> g_extra;
        void (*g_extraPress)(int){};
        std::atomic_bool g_mirroring{};
        std::atomic_bool g_workbenchPlace{};
        std::vector<std::uint32_t> g_stockPads;  // under g_mutex
        std::string g_savePrompt;  // under g_mutex

        // AdvanceMovie's thread only.
        bool g_hidden{}, g_mouseOff{};
        Opener g_opener;

        class Overlay final : public Client {
        public:
            void OnContextCreated(const fusionui::FrameContext& frame) override {
                fusionui::fo4::InitContext();
                fusionui::icons::Load(frame.d3d);
            }

            void Draw(const fusionui::FrameContext& frame) override {
                fusionui::icons::Load(frame.d3d);
                std::vector<hintbar::Hint> hints;
                {
                    std::lock_guard lock(g_mutex);
                    hints = g_hints;
                }
                if (hints.empty()) return;
                std::vector<std::string> labels;
                labels.reserve(hints.size());
                for (const auto& hint : hints) labels.push_back(menuparts::Caption(hint.label));
                std::vector<fusionui::fo4::Hint> shown;
                for (std::size_t i = 0; i < hints.size(); ++i)
                    shown.push_back({hints[i].pad, hints[i].key.c_str(), labels[i].c_str(), hints[i].enabled, hints[i].flashing});
                const float fade = statushud::HintBarAlpha();
                if (fade <= 0) return;
                // A hidden bar would still take clicks on its invisible hints.
                namespace layout = fusionui::fo4::hud::layout;
                if (!layout::Saved(layout::CurrentFamily())[fusionui::fo4::hud::LayoutId::HintBar].visible) return;
                fusionui::fo4::hud::Begin("##fusionhud-hint-bar", fusionui::fo4::kFo76Stage);
                auto* list = fusionui::fo4::Canvas();
                const int first = list->VtxBuffer.Size;
                const int clicked = g_workbenchPlace ? fusionui::fo76::HintBar(shown, fusionui::styles::controls::kFo76ScreenHintY) : menuparts::HudHintBar(shown);
                if (fade < 1)
                    for (int i = first; i < list->VtxBuffer.Size; ++i) {
                        auto& col = list->VtxBuffer[i].col;
                        const auto a = static_cast<float>(col >> IM_COL32_A_SHIFT & 0xFF) * fade;
                        col = (col & ~IM_COL32_A_MASK) | static_cast<ImU32>(a + 0.5F) << IM_COL32_A_SHIFT;
                    }
                fusionui::fo4::hud::End();
                if (clicked < 0 || static_cast<std::size_t>(clicked) >= hints.size()) return;
                std::lock_guard lock(g_mutex);
                if (hints[clicked].stock >= 0) g_press = hints[clicked].stock;
                else if (hints[clicked].extra >= 0) g_pressExtra = hints[clicked].extra;
            }
        };
        Overlay g_overlay;

        // ButtonBarHolder_mc > ButtonHintBar_mc (BSButtonHintBar) > ButtonHintBarInternal_mc > one BSButtonHint per shown
        // hint, in the bar's order.
        template <class F>
        void ForEachStockHint(const Value& holder, F&& visit) {
            const auto bar = stock::Member(holder, "ButtonHintBar_mc");
            if (!stock::Flag(bar, "visible", true)) return;
            int index = 0;
            stock::ForEachChild(bar, [&](Value& inner) {
                stock::ForEachChild(inner, [&](Value& hint) {
                    if (stock::Member(hint, "ButtonText").IsString()) visit(index++, hint);
                });
            });
        }

        std::vector<hintbar::StockHint> ReadStock(const Value& holder) {
            std::vector<hintbar::StockHint> hints;
            ForEachStockHint(holder, [&](int, Value& hint) {
                hintbar::StockHint read{.visible = stock::Flag(hint, "ButtonVisible")};
                if (read.visible) {
                    read.text = stock::String(hint, "ButtonText");
                    read.pcKey = stock::String(hint, "PCKey");
                    read.secondaryPcKey = stock::String(hint, "SecondaryPCKey");
                    read.controller = stock::String(hint, "ControllerButton");
                    read.secondaryController = stock::String(hint, "SecondaryControllerButton");
                    read.disabled = stock::Flag(hint, "ButtonDisabled");
                    read.secondaryDisabled = stock::Flag(hint, "SecondaryButtonDisabled");
                    // SetFlashing plays IconHolderInstance's "Flashing" loop.
                    read.flashing = stock::String(stock::Member(hint, "IconHolderInstance"), "currentLabel") == "Flashing";
                }
                hints.push_back(std::move(read));
            });
            return hints;
        }

        bool OwnHintsOpen() {
            std::vector<std::string> menus;
            {
                std::lock_guard lock(g_mutex);
                menus.assign(g_own.begin(), g_own.end());
            }
            return std::ranges::any_of(menus, [](const std::string& menu) { return menurefs::IsOpen(RE::BSFixedString(menu.c_str())); });
        }

        std::atomic_uint64_t g_signature{};

        void Publish(std::vector<hintbar::Hint> hints) {
            auto signature = contextual::kSeed;
            for (const auto& hint : hints) signature = contextual::Mix(contextual::Mix(signature, hint.key), hint.label);
            g_signature = signature;
            std::lock_guard lock(g_mutex);
            g_hints = std::move(hints);
        }

        void SetMouse(Value& holder, bool off) {
            if (std::exchange(g_mouseOff, off) != off) holder.SetMember("mouseChildren", Value(!off));
        }

        void SyncSavePrompt(const Value& root) {
            auto panel = stock::Member(root, "PromptMenuPanel_mc");
            if (!panel.IsDisplayObject()) return;
            const auto message = stock::Member(panel, "MessageHolder_mc");
            auto prompt = notices::SavePrompt(stock::Flag(message, "visible"), stock::String(stock::Member(message, "textField"), "text"));
            {
                std::lock_guard lock(g_mutex);
                g_savePrompt = std::move(prompt);
            }
            const double alpha = statushud::DrawsMessages() ? 0.0 : 1.0;
            if (stock::Number(panel, "alpha", 1.0) != alpha) panel.SetMember("alpha", Value(alpha));
        }

        void Sync(RE::IMenu& menu) {
            if (!menu.menuObj.IsObject()) return;
            SyncSavePrompt(menu.menuObj);
            auto holder = stock::Member(menu.menuObj, "ButtonBarHolder_mc");
            std::vector<std::uint32_t> pads;
            for (const auto& hint : ReadStock(holder))
                if (hint.visible)
                    for (const auto& glyph : {hint.controller, hint.secondaryController})
                        if (const auto pad = hintbar::GlyphPad(glyph); pad != hintbar::kNoPad) pads.push_back(pad);
            {
                std::lock_guard lock(g_mutex);
                g_stockPads = std::move(pads);
            }
            // PlayBinkMenu (Game.PlayBink, the new-game intro) hands its skip hint to this bar and can play under a fade or
            // load, when FusionUI draws no overlay (OverlayDraws): the mirror may never show it, so the stock bar does.
            const bool movie = menurefs::IsOpen(RE::BSFixedString("PlayBinkMenu"));
            const auto rule = movie ? hintbar::Rule{} : hintbar::Decide(settings::Elements(), OwnHintsOpen());
            if (!rule.hideStock) {
                g_mirroring = false;
                if (std::exchange(g_hidden, false)) {
                    holder.SetMember("alpha", Value(1.0));
                    SetMouse(holder, false);
                    fusionui::Close(g_overlay);
                    g_opener = {};
                    Publish({});
                    spdlog::info("hint bar: the stock bar is back ({})", movie ? "a Bink movie plays" : "[General] sElements is not \"on\"");
                }
                return;
            }
            if (!std::exchange(g_hidden, true)) spdlog::info("hint bar: FusionHUD draws the stock hints ([General] sElements = \"on\")");
            // Only the bar, so the save prompt's panel can still show. The title menu and terminals zero the whole movie
            // and leave it that way. A reopened ButtonBarMenu starts with its bar at alpha 1.
            if (stock::Number(menu.menuObj, "alpha", 1.0) != 1.0) menu.menuObj.SetMember("alpha", Value(1.0));
            if (stock::Number(holder, "alpha", 1.0) != 0.0) holder.SetMember("alpha", Value(0.0));
            // At alpha 0 Flash still hit-tests the stock hints; while the mirror draws, its clicks are the only ones.
            SetMouse(holder, rule.mirror);
            std::optional<int> press, pressExtra;
            std::vector<hintbar::ExtraHint> extra;
            void (*extraPress)(int){};
            {
                std::lock_guard lock(g_mutex);
                press = std::exchange(g_press, std::nullopt);
                pressExtra = std::exchange(g_pressExtra, std::nullopt);
                extra = g_extra;
                extraPress = g_extraPress;
            }
            if (pressExtra && rule.mirror && extraPress) extraPress(*pressExtra);
            if (press && rule.mirror)
                ForEachStockHint(holder, [&](int index, Value& hint) {
                    if (index != *press) return;
                    const Value none;
                    hint.Invoke("onTextClick", nullptr, &none, 1);
                });
            const bool shown = rule.mirror && stock::Flag(menu.menuObj, "visible", true) && stock::Flag(holder, "visible", true);
            g_mirroring = shown;
            const auto translate = [](std::string_view key) { return fusionframework::translations::Translate(key); };
            Publish(shown ? hintbar::Merge(hintbar::Mirror(ReadStock(holder), translate), extra) : std::vector<hintbar::Hint>{});
            g_opener.Step(g_overlay);
        }

        class CloseWatch : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                if (event.opening) return RE::BSEventNotifyControl::kContinue;
                if (event.menuName == kMenu) {
                    g_mirroring = false;
                    Publish({});
                }
                std::lock_guard lock(g_mutex);
                if (event.menuName == kMenu) g_stockPads.clear();
                if (const auto found = g_own.find(event.menuName.c_str()); found != g_own.end()) g_own.erase(found);
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        void AdvanceButtonBar(RE::IMenu* menu, float delta, std::uint64_t time) {
            g_advance(menu, delta, time);
            Sync(*menu);
        }
    }

    std::uint64_t HintSignature() { return g_signature; }

    std::string SavePrompt() {
        std::lock_guard lock(g_mutex);
        return g_savePrompt;
    }

    void OwnHints(std::string_view menu, bool own) {
        std::lock_guard lock(g_mutex);
        if (own) g_own.emplace(menu);
        else if (const auto found = g_own.find(menu); found != g_own.end()) g_own.erase(found);
    }

    void SetWorkbenchPlace(bool on) { g_workbenchPlace = on; }

    std::vector<std::uint32_t> StockPads() {
        std::lock_guard lock(g_mutex);
        return g_stockPads;
    }

    bool SetExtraHints(std::vector<hintbar::ExtraHint> hints, void (*press)(int index)) {
        std::lock_guard lock(g_mutex);
        g_extra = std::move(hints);
        g_extraPress = press;
        return g_mirroring;
    }

    void Install() {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) return;
        fusionui::Register(g_overlay, {.name = "FusionHUDHintBar", .modal = false, .opensAtTitle = true, .showsOverPauseMenu = true});
        static CloseWatch watch;
        ui->RegisterSink<RE::MenuOpenCloseEvent>(&watch);
        REL::Relocation<std::uintptr_t> vtable{RE::VTABLE::ButtonBarMenu[0]};
        ArmAndWrite(vtable, 0x04, g_advance, AdvanceButtonBar);
        spdlog::info("hint bar: hooked to ButtonBarMenu ([General] sElements)");
    }
}
