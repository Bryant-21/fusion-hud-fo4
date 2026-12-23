#include "pch.h"
#include "workshop/Placement.h"
#include "workshop/Workshop.h"
#include "workshop/core/PlacementRules.h"
#include "GameIDs.h"
#include "core/PathText.h"
#include "hud/Settings.h"
#include "hud/UiText.h"
#include "hud/Keybinds.h"
#include "fusionframework/Hooks.h"

#include <RE/W/Workshop.h>

#include <array>
#include <atomic>
#include <optional>

namespace fusionhud::workshop::placement {
    namespace {
        constexpr std::size_t kAddHitSlot = 3;

        std::atomic<Mode> g_mode{Mode::Snap};
        std::atomic_bool g_workshop{}, g_canCycle{}, g_checks{};
        // The cycled mode a read-only FusionHUD.toml could not take; it wins for the session.
        std::optional<Mode> g_unsaved;
        RE::ObjectRefHandle g_workshopRef;
        // The failure Update's last pass waived, 0 for none.
        std::uint8_t g_waived{};

        bool (*g_isLocationValid)(RE::TESObjectREFR*){};
        void (*g_shaderColor)(int){};
        void (*g_addHit)(void*, const void*){};

        std::uint8_t& InternalStatus() {
            static REL::Relocation<std::uint8_t*> status{ids::Workshop::InternalPlacementStatus};
            return *status;
        }

        // An object being placed or held, not a wire, and not one Modify's Replace or a blueprint drives.
        bool Placing() {
            if (!g_workshop || modify::Placing()) return false;
            static REL::Relocation<bool (*)()> wiring{ids::Workshop::IsPlacementItemWire};
            static REL::Relocation<bool (*)()> building{ids::Workshop::NewItemMode};
            static REL::Relocation<bool (*)()> holding{ids::Workshop::HasActiveEditItem};
            const auto* data = RE::Workshop::GetCurrentPlacementItemData();
            const auto item = data && data->isSet ? data->placementItem.get() : nullptr;
            return item && item->Get3D() && !wiring() && (building() || holding());
        }

        // The mode's waiver for the object being placed, while the whole of it is inside the workshop's build area. FO4
        // reports floating ahead of an attached wire that no longer fits, so the wires are asked on their own.
        bool Waives(const RE::TESObjectREFR* ref) {
            const auto mode = g_mode.load();
            if (mode == Mode::Snap || !ref || !Placing() || RE::Workshop::GetCurrentPlacementItemData()->placementItem.get().get() != ref ||
                !Waivable(mode, RefusalStatus(InternalStatus(), g_waived)))
                return false;
            static REL::Relocation<bool*> wiresValid{ids::Workshop::AllAttachedSplinesValid};
            if (!*wiresValid) return false;
            const auto workshop = g_workshopRef.get();
            static REL::Relocation<bool (*)(const RE::TESObjectREFR&, const RE::TESObjectREFR&)> within{ids::Workshop::IsReferenceWithinBuildableArea};
            return workshop && within(*workshop, *ref);
        }

        // Update asks it every frame and PlaceCurrentReference again before it commits a non-wire object.
        bool IsLocationValid(RE::TESObjectREFR* ref) { return g_isLocationValid(ref) || Waives(ref); }

        // Update's last colour call, before it copies the internal status out and notifies: the one place to turn a
        // waived failure valid with a matching colour. Asks the whole IsLocationValid chain, so a provider can still refuse.
        void ShaderColor(int color) {
            g_waived = 0;
            if (color == 3 && g_mode != Mode::Snap) {
                const auto reason = InternalStatus();
                const auto item = RE::Workshop::GetCurrentPlacementItemData()->placementItem.get();
                static REL::Relocation<bool (*)(RE::TESObjectREFR*)> valid{ids::Workshop::IsLocationValid};
                if (Waives(item.get()) && valid(item.get())) {
                    g_waived = reason;
                    InternalStatus() = kValidPlacement;
                    color = 1;
                    // Update names what the object rests on only when FO4 itself accepts the spot; what it passed over
                    // earlier must not become its parent.
                    static REL::Relocation<RE::ObjectRefHandle*> settledOn{ids::Workshop::CurrentSettledRef};
                    settledOn->reset();
                }
            }
            g_shaderColor(color);
        }

        // The connect-point collector's addHit does all snap matching; skipping it drops every snap without touching the
        // snap points themselves.
        void AddHit(void* collector, const void* hit) {
            if (g_mode != Mode::Snap && Placing()) return;
            g_addHit(collector, hit);
        }

        std::string ModeName(Mode mode) {
            switch (mode) {
                case Mode::Collide: return i18n::Text("$FusionHUD_PlacementCollide", "Collide");
                case Mode::Free: return i18n::Text("$FusionHUD_PlacementFree", "Free");
                default: return i18n::Text("$FusionHUD_PlacementSnap", "Snap");
            }
        }

        // A queued place request must wait for Update to check the new rules, Free to Snap above all.
        void SetMode(Mode mode) {
            if (g_mode.exchange(mode) == mode) return;
            static REL::Relocation<std::uint8_t*> external{ids::Workshop::ExternalPlacementStatus};
            *external = static_cast<std::uint8_t>(RE::Workshop::PlacementStatusValue::kUnsupported);
        }

        Mode Saved(const fusionframework::config::Document& settings) {
            return g_unsaved.value_or(ModeFromKey(settings.GetString("Workshop", "sPlacementMode", "snap")));
        }

        bool MenuOn(const fusionframework::config::Document& settings) { return settings.GetBool("Workshop", "bEnabled", true); }

        // With our menu off FO4's own menu places by FO4's own rules, whatever mode was saved.
        Mode Wanted(const fusionframework::config::Document& settings) { return MenuOn(settings) ? Saved(settings) : Mode::Snap; }

        void Save(Mode mode) {
            const bool saved = settings::Update([mode](fusionframework::config::Document& doc) { doc.Set("Workshop", "sPlacementMode", std::string{ModeKey(mode)}); });
            if (!saved && !g_unsaved) spdlog::warn("workshop placement: could not save the mode to {}; it holds for this session", pathtext::Utf8(settings::Path()));
            g_unsaved = saved ? std::nullopt : std::optional{mode};
        }

        class ModeWatch final : public RE::BSTEventSink<RE::Workshop::WorkshopModeEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::Workshop::WorkshopModeEvent& event, RE::BSTEventSource<RE::Workshop::WorkshopModeEvent>*) override {
                g_workshopRef = event.start && event.workshop ? event.workshop->GetHandle() : RE::ObjectRefHandle{};
                g_workshop = event.start;
                g_canCycle = false;
                if (event.start) SetMode(Wanted(*settings::Effective()));
                return RE::BSEventNotifyControl::kContinue;
            }
        } g_modeWatch;
    }

    void Tick() {
        const auto effective = settings::Effective();
        // The settings page or an edited TOML can change the mode mid-workshop.
        if (g_checks) SetMode(Wanted(*effective));
        g_canCycle = g_checks && MenuOn(*effective) && Placing();
    }

    bool Cycling() { return g_canCycle; }

    std::string ModeLabel() { return g_checks && g_workshop ? ModeName(g_mode) : std::string{}; }

    std::string Label() {
        const auto mode = ModeLabel();
        return mode.empty() ? mode : std::vformat(i18n::Text("$FusionHUD_PlacementNotice", "Placement: {}"), std::make_format_args(mode));
    }

    void Cycle() {
        if (!g_checks || !g_workshop) return;
        SetMode(Next(g_mode));
        Save(g_mode);
        spdlog::info("workshop placement: {}", ModeName(g_mode));
        RE::SendHUDMessage::ShowHUDMessage(Label().c_str(), nullptr, false, false);
    }

    bool TakeKey(const RE::ButtonEvent& button) {
        // With the default keys (R / X) this is the workshop's Scrap / Store, which neither applies while placing or holding.
        if (Blocked() || !g_canCycle || !keybinds::Is(button, "placementCycleKey")) return false;
        if (button.QJustPressed())
            F4SE::GetTaskInterface()->AddTask([] {
                if (Placing()) Cycle();
            });
        return true;
    }

    std::optional<std::pair<std::uint32_t, std::string>> Hint() {
        if (!g_canCycle) return std::nullopt;
        return std::pair{static_cast<std::uint32_t>(keybinds::Key("placementCycleKey").first), Label()};
    }

    void InstallChecks() {
        // That plugin owns these checks when it is loaded.
        if (GetModuleHandleW(L"place.dll")) {
            spdlog::info("workshop placement: another placement plugin (place.dll) is loaded; Snap / Collide / Free stand down");
            return;
        }
        const std::array hooks{
            fusionframework::hooks::Hook{ids::Workshop::IsLocationValid, reinterpret_cast<void*>(&IsLocationValid), reinterpret_cast<void**>(&g_isLocationValid)},
            fusionframework::hooks::Hook{ids::Workshop::SetVatsShaderColor, reinterpret_cast<void*>(&ShaderColor), reinterpret_cast<void**>(&g_shaderColor)}};
        if (!fusionframework::hooks::Install(hooks, "workshop placement modes")) return;
        REL::Relocation<std::uintptr_t> collector{RE::VTABLE::Workshop__hknpClosestConnectPointCollector[0]};
        ArmAndWrite(collector, kAddHitSlot, g_addHit, &AddHit);
        g_checks = true;
    }

    void Install() {
        if (!g_checks) return;
        RE::Workshop::RegisterForWorkshopModeEvent(&g_modeWatch);
        spdlog::info("workshop placement: Snap / Collide / Free hooked");
    }
}
