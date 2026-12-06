#include "pch.h"
#include "GameIDs.h"
#include "hud/Pull.h"
#include "pipboy/Parts.h"
#include "pipboy/core/EffectIcon.h"

#include <MinHook.h>
#include <span>

// The engine drops a spell it cannot classify from the Pip-Boy and HUD active-effects lists; a provider's spellIcon
// gives it an icon, so it shows.
namespace fusionhud::pipboy::effecticons {
namespace {
using GetItemIconIDFn = std::uint32_t (*)(RE::TESForm*, const RE::BGSInventoryItem::Stack*);

GetItemIconIDFn g_original{};
bool g_armed = false;

std::uint32_t GetItemIconIDHook(RE::TESForm* form, const RE::BGSInventoryItem::Stack* stack)
{
    // Every inventory row's icon goes through here, so only spells pay for the provider call.
    if (form && form->GetFormType() == RE::ENUM_FORM_ID::kSPEL)
        if (const auto icon = pull::SpellIcon(form)) return *icon;
    return g_original(form, stack);
}
}

bool Install()
{
    if (g_armed) return true;
    const REL::Relocation<std::uintptr_t> target{ids::PipboyInventoryData::GetItemIconID};
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(target.address());
    if (!core::MatchesGetItemIconIDEntry(std::span{bytes, core::kGetItemIconIDSignatureLength})) {
        spdlog::error("Pip-Boy effects: GetItemIconID bytes differ; provider spell icons stay hidden");
        return false;
    }
    const auto init = MH_Initialize();
    if (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) {
        spdlog::error("Pip-Boy effects: MinHook initialization failed: {}", MH_StatusToString(init));
        return false;
    }
    auto* address = reinterpret_cast<void*>(target.address());
    const auto created = MH_CreateHook(address, reinterpret_cast<void*>(GetItemIconIDHook), reinterpret_cast<void**>(&g_original));
    if (created != MH_OK) {
        spdlog::error("Pip-Boy effects: GetItemIconID hook unavailable: {}", MH_StatusToString(created));
        return false;
    }
    const auto enabled = MH_EnableHook(address);
    if (enabled != MH_OK) {
        MH_RemoveHook(address);
        spdlog::error("Pip-Boy effects: GetItemIconID hook enable failed: {}", MH_StatusToString(enabled));
        return false;
    }
    g_armed = true;
    spdlog::info("Pip-Boy effects: spell icon hook installed");
    return true;
}
}
