#include "pch.h"
#include "vats/Vats.h"
#include "vats/core/VatsRules.h"
#include "lockterm/Stock.h"
#include "styles/common/Vats.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "fusionui/fo4/Hud.h"
#include "fusionui/fo4/Style.h"
#include "hud/ButtonBar.h"
#include "hud/Client.h"
#include "hud/HudRules.h"
#include "hud/Settings.h"
#include "hud/StatusHud.h"

#include <chrono>
#include <mutex>

namespace fusionhud::vats {
    namespace {
        using Value = Scaleform::GFx::Value;
        using Advance = void (*)(RE::IMenu*, float, std::uint64_t);
        namespace menurefs = fusionui::fo4::menurefs;
        namespace stock = lockterm::stock;

        bool Blocked() {
            return menurefs::IsOpen<RE::PauseMenu>() || menurefs::IsOpen<RE::Console>() || menurefs::IsOpen<RE::MessageBoxMenu>();
        }

        // Zeroes clips' alpha (neither the movies' AS3 nor the engine writes it on these) and gives it back.
        struct AlphaLease {
            std::vector<std::pair<Value, double>> clips;
            std::string_view menu;

            void Hide(Value clip) {
                if (!clip.IsDisplayObject()) return;
                const double alpha = stock::Number(clip, "alpha", 1);
                if (alpha == 0) return;
                clips.emplace_back(clip, alpha);
                clip.SetMember("alpha", Value{0.0});
            }
            void HideBar() const { buttonbar::OwnHints(menu, true); }
            void Restore() {
                for (auto& [clip, alpha] : clips) clip.SetMember("alpha", Value{alpha});
                clips.clear();
                buttonbar::OwnHints(menu, false);
            }
        };

        std::vector<Hint> Hints(const Value& ownBar) {
            auto stockHints = stock::ButtonBarHints();
            if (stockHints.empty()) stockHints = stock::Hints(ownBar);
            std::vector<Hint> hints;
            for (const auto& hint : stockHints)
                if (hint.visible && !hint.label.empty())
                    // EnableCriticalButton is the only hint that flashes, exactly while it is enabled.
                    hints.push_back({hint.key, stock::Shown(hint), hint.enabled, hint.key == "Space" && hint.enabled});
            return hints;
        }

        template <class Screen>
        class Layer final : public Client {
        public:
            explicit Layer(Screen screen) : screen_(screen) {}

            void OnContextCreated(const fusionui::FrameContext& frame) override {
                fusionui::fo4::InitContext();
                fusionui::icons::Load(frame.d3d);
            }

            void Draw(const fusionui::FrameContext& frame) override {
                fusionui::icons::Load(frame.d3d);
                fusionui::DrawsHud();
                fusionui::fo4::hud::Begin(screen_.id, fusionui::fo4::kFo76Stage);
                screen_.Draw();
                fusionui::fo4::hud::End();
            }

        private:
            Screen screen_;
        };

        constexpr std::string_view kVats = "VATSMenu";
        REL::Relocation<Advance> g_vatsAdvance;
        std::mutex g_vatsMutex;
        View g_vatsView;

        struct VatsScreen {
            const char* id = "##fusionhud-vats";
            void Draw() const {
                View view;
                {
                    std::lock_guard lock(g_vatsMutex);
                    view = g_vatsView;
                }
                vats::Draw(view);
            }
        };
        Layer<VatsScreen> g_vatsLayer{VatsScreen{}};

        // AdvanceMovie's thread only.
        RE::IMenu* g_vatsMenu{};
        bool g_vatsSkip{};
        AlphaLease g_vatsLease{.menu = kVats};
        Opener g_vatsOpener;
        std::chrono::steady_clock::time_point g_vatsOpened;

        bool Playing(const Value& clip) {
            if (!clip.IsDisplayObject() || !stock::Flag(clip, "visible", false)) return false;
            const double frame = stock::Number(clip, "currentFrame", 1);
            return frame > 1 && frame < stock::Number(clip, "totalFrames", 1);
        }

        // root1.MenuInstance (VATSMenu.as) and its PartInfos, scaled to its ExactFit stage.
        View ReadVats(const Value& menuObj) {
            View view;
            const auto stage = stock::Member(menuObj, "stage");
            const double width = std::max(stock::Number(stage, "stageWidth", 1280), 1.0);
            const double height = std::max(stock::Number(stage, "stageHeight", 720), 1.0);
            auto parts = stock::Member(menuObj, "PartInfos");
            for (std::uint32_t i = 0, count = parts.IsArray() ? parts.GetArraySize() : 0; i < count; ++i) {
                Value part;
                if (!parts.GetElement(i, &part) || !part.IsDisplayObject()) continue;
                Limb limb;
                limb.visible = stock::Flag(part, "visible", false);
                limb.at = {static_cast<float>(stock::Number(part, "x") / width), static_cast<float>(stock::Number(part, "y") / height)};
                const auto chance = stock::Member(part, "ChanceToHit");
                if (stock::Flag(chance, "visible", false)) limb.chance = Chance(stock::String(chance, "text"));
                limb.name = stock::String(stock::Member(part, "NameTextField"), "text");
                limb.health = static_cast<float>(std::clamp(stock::Number(stock::Member(part, "HealthBarIndicator"), "scaleX", 1), 0.0, 1.0));
                const auto brackets = stock::Member(part, "TargetBracketsInstance");
                limb.queued = Queued(stock::Flag(brackets, "visible", false), stock::Number(brackets, "currentFrame", 0));
                view.limbs.push_back(std::move(limb));
            }
            const double selected = stock::Number(menuObj, "SelectedPart", -1);
            view.selected = selected >= 0 && selected < static_cast<double>(view.limbs.size()) ? static_cast<int>(selected) : -1;
            const auto resistances = stock::Member(menuObj, "ResistancesInstance");
            if (stock::Flag(resistances, "visible", false)) {
                view.level = stock::String(stock::Member(resistances, "Level"), "text");
                auto data = stock::Member(menuObj, "ResistanceData");
                for (std::uint32_t i = 0, count = data.IsArray() ? data.GetArraySize() : 0; i < count; ++i) {
                    Value entry;
                    if (!data.GetElement(i, &entry) || !entry.IsObject()) continue;
                    // SelectTarget stores text as an int; the stock entry's TextField converts it.
                    view.resistances.push_back({hudrules::ResistanceKey(static_cast<int>(stock::Number(entry, "damageType"))),
                                                std::to_string(static_cast<int>(stock::Number(entry, "text"))), stock::Flag(entry, "bImmune")});
                }
            }
            view.criticalApplied = Playing(stock::Member(menuObj, "ApplyCriticalInstance"));
            view.lucky = Playing(stock::Member(menuObj, "FourLeafInstance"));
            view.hints = Hints(stock::Member(menuObj, "ButtonHintInstance"));
            for (const auto& hint : view.hints)
                if (hint.key == "Space") {
                    view.playback = true;
                    view.criticalReady = hint.enabled;
                }
            view.age = std::chrono::duration<float>(std::chrono::steady_clock::now() - g_vatsOpened).count();
            return view;
        }

        void ResetVats() {
            fusionui::Close(g_vatsLayer);
            g_vatsLease.Restore();
            g_vatsMenu = nullptr;
            g_vatsSkip = false;
            g_vatsOpener = {};
        }

        void RefreshVats(RE::IMenu& menu) {
            if (g_vatsMenu != &menu) {
                ResetVats();
                g_vatsMenu = &menu;
                g_vatsOpened = std::chrono::steady_clock::now();
                g_vatsSkip = !settings::Effective()->GetBool("VATS", "bEnabled", true) || !menu.menuObj.IsObject();
                if (!g_vatsSkip) spdlog::info("vats: native screen over {}", kVats);
            }
            if (g_vatsSkip) return;
            auto view = ReadVats(menu.menuObj);
            {
                std::lock_guard lock(g_vatsMutex);
                g_vatsView = std::move(view);
            }
            if (Blocked()) {
                fusionui::Close(g_vatsLayer);
                g_vatsOpener = {};
                g_vatsLease.Restore();
                return;
            }
            // Every child of MenuInstance: the PartInfos (new ones arrive with each target), the resistances, the
            // critical clips and the hint bar.
            stock::ForEachChild(menu.menuObj, [](Value& child) { g_vatsLease.Hide(child); });
            g_vatsLease.HideBar();
            // AdvanceMovie captured the render tree before this lease.
            if (menu.uiMovie) menu.uiMovie->Capture();
            if (g_vatsOpener.Step(g_vatsLayer) == Opener::State::Failed) {
                spdlog::warn("vats: FusionUI could not open the screen; using the stock VATS");
                fusionui::Close(g_vatsLayer);
                g_vatsLease.Restore();
                g_vatsSkip = true;
            }
        }

        void AdvanceVats(RE::IMenu* menu, float delta, std::uint64_t time) {
            g_vatsAdvance(menu, delta, time);
            RefreshVats(*menu);
        }

        constexpr std::string_view kScope = "ScopeMenu";
        REL::Relocation<Advance> g_scopeAdvance;
        std::mutex g_scopeMutex;
        Scope g_scopeView;

        struct ScopeScreen {
            const char* id = "##fusionhud-scope";
            void Draw() const {
                Scope scope;
                {
                    std::lock_guard lock(g_scopeMutex);
                    scope = g_scopeView;
                }
                namespace layout = fusionui::fo4::hud::layout;
                scope.hudAp = statushud::DrawsAp() && layout::Saved(layout::CurrentFamily())[fusionui::fo4::hud::LayoutId::Ap].visible;
                DrawScope(scope);
            }
        };
        Layer<ScopeScreen> g_scopeLayer{ScopeScreen{}};

        RE::IMenu* g_scopeMenu{};
        bool g_scopeSkip{};
        float g_scopeZoom{};
        AlphaLease g_scopeLease{.menu = kScope};
        Opener g_scopeOpener;

        // The equipped weapon's zoom (its instance's BGSZoomData), read once per scope.
        float WeaponZoom(RE::PlayerCharacter& player) {
            RE::BGSObjectInstance equipped{nullptr, nullptr};
            player.GetEquippedItem(&equipped, RE::BGSEquipIndex{0});
            const auto* weapon = equipped.object ? equipped.object->As<RE::TESObjectWEAP>() : nullptr;
            if (!weapon) return 0;
            const auto* data = equipped.instanceData ? static_cast<RE::TESObjectWEAP::InstanceData*>(equipped.instanceData.get()) : &weapon->weaponData;
            return data && data->zoomData ? Magnification(data->zoomData->zoomData.fovMult) : 0.0F;
        }

        // Holding breath drains the action cost value (AP) every frame of ScopeMenu::AdvanceMovie.
        float Breath(RE::PlayerCharacter& player) {
            const auto* values = RE::ActorValue::GetSingleton();
            if (!values || !values->actionPoints) return 1;
            const auto& ap = *values->actionPoints;
            const float maximum = player.GetPermanentActorValue(ap) + player.GetModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, ap);
            const float current = player.GetActorValue(ap);
            return maximum > 0 && std::isfinite(current) ? std::clamp(current / maximum, 0.0F, 1.0F) : 1.0F;
        }

        void ResetScope() {
            fusionui::Close(g_scopeLayer);
            g_scopeLease.Restore();
            g_scopeMenu = nullptr;
            g_scopeSkip = false;
            g_scopeOpener = {};
        }

        void RefreshScope(RE::IMenu& menu) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (g_scopeMenu != &menu) {
                ResetScope();
                g_scopeMenu = &menu;
                g_scopeSkip = !settings::Effective()->GetBool("Scope", "bEnabled", false) || !menu.menuObj.IsObject() || !player;
                g_scopeZoom = player ? WeaponZoom(*player) : 0.0F;
                if (!g_scopeSkip) spdlog::info("scope: native read-out over {} (zoom {:.1f}x)", kScope, g_scopeZoom);
            }
            if (g_scopeSkip) return;
            Scope scope;
            const auto hints = Hints(stock::Member(menu.menuObj, "ButtonHintInstance"));
            scope.hintShown = !hints.empty();
            if (!hints.empty()) scope.hold = hints.front();
            scope.breath = Breath(*player);
            scope.zoom = g_scopeZoom;
            {
                std::lock_guard lock(g_scopeMutex);
                g_scopeView = std::move(scope);
            }
            if (Blocked()) {
                fusionui::Close(g_scopeLayer);
                g_scopeOpener = {};
                g_scopeLease.Restore();
                return;
            }
            g_scopeLease.Hide(stock::Member(menu.menuObj, "ButtonHintInstance"));
            g_scopeLease.HideBar();
            if (g_scopeOpener.Step(g_scopeLayer) == Opener::State::Failed) {
                spdlog::warn("scope: FusionUI could not open the read-out; using the stock hint");
                fusionui::Close(g_scopeLayer);
                g_scopeLease.Restore();
                g_scopeSkip = true;
            }
        }

        void AdvanceScope(RE::IMenu* menu, float delta, std::uint64_t time) {
            g_scopeAdvance(menu, delta, time);
            RefreshScope(*menu);
        }

        class CloseWatch : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                if (!event.opening && event.menuName == kVats) ResetVats();
                if (!event.opening && event.menuName == kScope) ResetScope();
                // The menu stops advancing under the pause menu and console, so Refresh's Blocked() never runs; it reopens after.
                if (event.opening && (event.menuName == RE::PauseMenu::MENU_NAME || event.menuName == RE::Console::MENU_NAME)) fusionui::Close(g_vatsLayer), fusionui::Close(g_scopeLayer), g_vatsOpener = {}, g_scopeOpener = {};
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        CloseWatch g_closeWatch;
    }

    void InstallVats() {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) return;
        fusionui::Register(g_vatsLayer, {.name = "FusionHUDVats", .modal = false});
        ui->RegisterSink<RE::MenuOpenCloseEvent>(&g_closeWatch);
        REL::Relocation<std::uintptr_t> vtable{RE::VTABLE::VATSMenu[0]};
        ArmAndWrite(vtable, 0x04, g_vatsAdvance, AdvanceVats);
        spdlog::info("vats: hooked to VATSMenu ([VATS] bEnabled)");
    }

    void InstallScope() {
        if (!RE::UI::GetSingleton()) return;
        fusionui::Register(g_scopeLayer, {.name = "FusionHUDScope", .modal = false});
        REL::Relocation<std::uintptr_t> vtable{RE::VTABLE::ScopeMenu[0]};
        ArmAndWrite(vtable, 0x04, g_scopeAdvance, AdvanceScope);
        spdlog::info("scope: hooked to ScopeMenu ([Scope] bEnabled)");
    }
}
