#include "pch.h"
#include "hud/PowerArmorHud.h"
#include "GameIDs.h"
#include "fusionhud/Hud.h"

#include <MinHook.h>
#include <atomic>

namespace fusionhud::powerarmorhud {
    namespace {
        // PowerArmorGeometry::bPrevShouldBeVisible, the same on OG 1.10.163 and AE 1.11.x (decompiled): the visibility
        // UpdatePowerArmorHUD last acted on.
        constexpr std::size_t kPrevShouldBeVisible = 0x171;

        using Update = void (*)(void*);
        Update original{};
        std::atomic_bool hidden{};
        bool disabled{};

        void UpdatePowerArmorHUD(void* geometry) {
            original(geometry);
            if (hidden) {
                // The engine's own hide (HidePowerArmorGeometry). The whole dash NIF (dials, condition lamps, core counter,
                // visor plane) and PowerArmorHUDMenu draw through this renderer: culling the dash and plane alone left the
                // dials on screen in third person. Never through the geometry's node members: leaving power armor frees the
                // NIF and Releases this renderer but leaves pPADash / pPlane dangling (culling them crashed on exit), so
                // the renderer is looked up by name each time; it is gone from the list once released.
                static const RE::BSFixedString name{"PowerArmorRenderer"};
                if (auto* renderer = RE::Interface3D::Renderer::GetByName(name); renderer && renderer->enabled) renderer->Disable();
                disabled = true;
            } else if (std::exchange(disabled, false)) {
                // Handed back: the next update runs the engine's own show path, which enables the renderer and culls as it would.
                *reinterpret_cast<bool*>(static_cast<std::byte*>(geometry) + kPrevShouldBeVisible) = false;
            }
        }
    }

    void Install() {
        if (original) return;
        const auto status = MH_Initialize();
        if (status != MH_OK && status != MH_ERROR_ALREADY_INITIALIZED) {
            spdlog::error("power armor HUD: hook initialization failed");
            return;
        }
        REL::Relocation<std::uintptr_t> address{ids::PowerArmorGeometry::UpdatePowerArmorHUD};
        auto* target = reinterpret_cast<void*>(address.address());
        if (MH_CreateHook(target, reinterpret_cast<void*>(&UpdatePowerArmorHUD), reinterpret_cast<void**>(&original)) != MH_OK ||
            MH_EnableHook(target) != MH_OK) {
            spdlog::error("power armor HUD: UpdatePowerArmorHUD hook unavailable; the helmet HUD always shows");
            original = nullptr;
            return;
        }
        spdlog::info("power armor HUD: helmet hook installed");
    }

    void SetHidden(bool hide) { hidden = hide; }

    std::optional<helmetdial::Dial> CompassDial() {
        static const RE::BSFixedString rendererName{"PowerArmorRenderer"}, drumName{"Compass"};
        const auto* renderer = RE::Interface3D::Renderer::GetByName(rendererName);
        if (!renderer || !renderer->enabled) return std::nullopt;
        const auto root = renderer->screenAttachedElementRoot;
        const auto camera = renderer->nativeAspect;
        const auto* drum = root && camera ? root->GetObjectByName(drumName) : nullptr;
        if (!drum || !drum->parent) return std::nullopt;
        return helmetdial::Make(fusionui::screens::hud::kCompassHalfView, [&](float x, float y, float z) -> std::optional<ImVec2> {
            // The drum's own rotation is the heading its scale shows; markers are placed from the view instead.
            const auto world = drum->parent->world * (drum->local.translate + RE::NiPoint3{x, y, z} * drum->local.scale);
            float sx{}, sy{}, depth{};
            if (!camera->WorldPtToScreenPt3(world, sx, sy, depth, 1e-5F) || !std::isfinite(sx) || !std::isfinite(sy)) return std::nullopt;
            return ImVec2{sx, 1 - sy};
        });
    }
}
