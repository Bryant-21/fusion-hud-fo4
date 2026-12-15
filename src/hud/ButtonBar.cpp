#include "pch.h"
#include "inspect/BenchMode.h"
#include "repair/Repair.h"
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
#include <tuple>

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
        std::optional<hintbar::StockPress> g_press;
        std::optional<int> g_pressExtra;
        constexpr int kSlotStride = 1000;
        std::array<std::vector<hintbar::ExtraHint>, buttonbar::kExtraSlots> g_extra;
        std::array<void (*)(int), buttonbar::kExtraSlots> g_extraPress{};
        std::atomic_bool g_mirroring{};
        std::atomic_bool g_workbenchPlace{};
        std::vector<std::uint32_t> g_stockPads;  // under g_mutex
        std::vector<std::string> g_stockKeys;  // under g_mutex
        std::string g_savePrompt;  // under g_mutex

        // AdvanceMovie's thread only.
        bool g_hidden{};
        Opener g_opener;

        class Overlay final : public Client {
        public:
            void OnContextCreated(const fusionui::FrameContext& frame) override {
                fusionui::fo4::InitContext();
                fusionui::icons::Load(frame.d3d);
            }

            void Draw(const fusionui::FrameContext& frame) override {
                fusionui::DrawsHud();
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
                if (hints[clicked].stock >= 0) g_press = hints[clicked].Press();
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
                    if (stock::Member(hint, "ButtonVisible").IsBoolean()) visit(index++, hint);
                });
            });
        }

        std::vector<hintbar::StockHint> ReadStock(const Value& holder) {
            std::vector<hintbar::StockHint> hints;
            ForEachStockHint(holder, [&](int, Value& hint) {
                hintbar::StockHint read{.visible = stock::HintVisible(hint)};
                if (read.visible) {
                    read.text = stock::String(hint, "ButtonText");
                    read.pcKey = stock::String(hint, "PCKey");
                    if (inspect::benchActive) {
                        const auto key = hintbar::BareKey(read.pcKey);
                        if (inspect::benchAlternate && (key == "E" || key == "T")) read.visible = false;
                        else if (key == "E") read.pcKey = inspect::ActivateLabel();
                    }
                    read.secondaryPcKey = stock::String(hint, "SecondaryPCKey");
                    std::tie(read.controller, read.secondaryController) = stock::PadNames(hint);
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

        // The holder's own flag, not a cached one: a reopened ButtonBarMenu starts with its hints taking clicks again.
        void SetMouse(Value& holder, bool off) {
            if (stock::Flag(holder, "mouseChildren", true) == off) holder.SetMember("mouseChildren", Value(!off));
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
            std::vector<std::string> keys;
            auto stockHints = ReadStock(holder);
            for (const auto& hint : stockHints)
                if (hint.visible) {
                    for (const auto& glyph : {hint.controller, hint.secondaryController})
                        if (const auto pad = hintbar::GlyphPad(glyph); pad != hintbar::kNoPad) pads.push_back(pad);
                    for (const auto& key : {hint.pcKey, hint.secondaryPcKey}) keys.push_back(hintbar::BareKey(key));
                }
            {
                std::lock_guard lock(g_mutex);
                g_stockPads = std::move(pads);
                g_stockKeys = std::move(keys);
            }
            // PlayBinkMenu (Game.PlayBink, the new-game intro) hands its skip hint to this bar and can play under a fade or
            // load, when FusionUI draws no overlay (OverlayDraws): the mirror may never show it, so the stock bar does.
            const bool movie = menurefs::IsOpen(RE::BSFixedString("PlayBinkMenu"));
            const bool messageBox = menurefs::IsOpen<RE::MessageBoxMenu>();
            const auto rule = movie ? hintbar::Rule{} : hintbar::Decide(settings::Elements(), OwnHintsOpen(), messageBox);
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
            if (settings::Elements() == config::Elements::On && stock::Number(menu.menuObj, "alpha", 1.0) != 1.0) menu.menuObj.SetMember("alpha", Value(1.0));
            if (stock::Number(holder, "alpha", 1.0) != 0.0) holder.SetMember("alpha", Value(0.0));
            // At alpha 0 Flash still hit-tests the stock hints; while the mirror draws, its clicks are the only ones.
            SetMouse(holder, rule.mirror || messageBox);
            std::optional<hintbar::StockPress> press;
            std::optional<int> pressExtra;
            std::vector<hintbar::ExtraHint> extra;
            std::array<void (*)(int), buttonbar::kExtraSlots> extraPress{};
            {
                std::lock_guard lock(g_mutex);
                press = std::exchange(g_press, std::nullopt);
                pressExtra = std::exchange(g_pressExtra, std::nullopt);
                for (int slot = 0; slot < buttonbar::kExtraSlots; ++slot)
                    for (auto hint : g_extra[slot]) {
                        hint.index += slot * kSlotStride;
                        extra.push_back(std::move(hint));
                    }
                extraPress = g_extraPress;
            }
            if (inspect::benchAlternate && repair::Showing()) {
                press.reset();
                pressExtra.reset();
            }
            const int slot = pressExtra ? *pressExtra / kSlotStride : -1;
            const bool extraPressed = slot >= 0 && slot < buttonbar::kExtraSlots && rule.mirror && extraPress[slot];
            if (extraPressed) extraPress[slot](*pressExtra % kSlotStride);
            if (press && rule.mirror)
                ForEachStockHint(holder, [&](int index, Value& hint) {
                    if (index != press->stock) return;
                    const Value none;
                    hint.Invoke(press->Method(), nullptr, &none, 1);
                });
            // A press can change the bar; otherwise the read above is this advance's.
            if (rule.mirror && (extraPressed || press)) stockHints = ReadStock(holder);
            const bool shown = rule.mirror && stock::Flag(menu.menuObj, "visible", true) && stock::Flag(holder, "visible", true);
            // Under a message box the Pip-Boy's own hint row stays empty too.
            g_mirroring = shown || messageBox;
            const auto translate = [](std::string_view key) { return fusionframework::translations::Translate(key); };
            auto hints = shown ? hintbar::Merge(hintbar::Mirror(stockHints, translate), extra) : std::vector<hintbar::Hint>{};
            if (shown && inspect::benchAlternate) {
                // Move whole hints so each click retains its provider and action index.
                auto before = std::find_if(hints.begin(), hints.end(), [](const auto& hint) {
                    return hint.stock < 0 || hint.key == "TAB" || hint.key == "Tab";
                });
                for (const auto& key : {inspect::ActivateLabel(), inspect::SecondaryLabel()}) {
                    const auto action = std::find_if(before, hints.end(), [&](const auto& hint) {
                        return hint.extra >= 0 && hint.key == key;
                    });
                    if (action != hints.end()) before = std::rotate(before, action, action + 1);
                }
            }
            if (shown && inspect::benchActive) {
                const auto back = std::ranges::find_if(hints, [](const auto& hint) {
                    return hint.stock >= 0 && (hint.key == "TAB" || hint.key == "Tab");
                });
                if (back != hints.end()) std::rotate(back, back + 1, hints.end());
            }
            Publish(std::move(hints));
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
                if (event.menuName == kMenu) {
                    g_stockPads.clear();
                    g_stockKeys.clear();
                }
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

    std::vector<std::string> StockKeys() {
        std::lock_guard lock(g_mutex);
        return g_stockKeys;
    }

    std::vector<hintbar::ExtraHint> ExtraHintsBeside(int slot) {
        std::lock_guard lock(g_mutex);
        std::vector<hintbar::ExtraHint> hints;
        for (int other = 0; other < kExtraSlots; ++other)
            if (other != slot) hints.append_range(g_extra[other]);
        return hints;
    }

    bool SetExtraHints(std::vector<hintbar::ExtraHint> hints, void (*press)(int index), int slot) {
        std::lock_guard lock(g_mutex);
        g_extra[slot] = std::move(hints);
        g_extraPress[slot] = press;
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
