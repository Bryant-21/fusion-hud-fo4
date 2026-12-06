#include "pch.h"
#include "hud/PowerArmorHud.h"
#include "GameIDs.h"

#include <MinHook.h>
#include <atomic>

namespace fusionhud::powerarmorhud {
    namespace {
        // PowerArmorGeometry members UpdatePowerArmorHUD uses, the same on OG 1.10.163 and AE 1.11.x (decompiled): the dash
        // and the HUD plane it culls in third person, and the visibility it last acted on.
        constexpr std::size_t kDash = 0x110, kPlane = 0x118, kPrevShouldBeVisible = 0x171;

        using Update = void (*)(void*);
        Update original{};
        std::atomic_bool hidden{};
        bool culled{};

        void UpdatePowerArmorHUD(void* geometry) {
            original(geometry);
            auto* base = static_cast<std::byte*>(geometry);
            if (hidden) {
                for (const auto offset : {kDash, kPlane})
                    if (auto* node = *reinterpret_cast<RE::NiAVObject**>(base + offset)) node->SetAppCulled(true);
                culled = true;
            } else if (std::exchange(culled, false)) {
                // Handed back: the next update runs the engine's own show path, which sets each node as it would.
                *reinterpret_cast<bool*>(base + kPrevShouldBeVisible) = false;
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
}
