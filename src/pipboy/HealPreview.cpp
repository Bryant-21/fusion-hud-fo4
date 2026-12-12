#include "pch.h"
#include "GameIDs.h"
#include "core/HealRules.h"
#include "fusionframework/Hooks.h"
#include "hud/HealHotkey.h"
#include "pipboy/Parts.h"

// Pipboy_BottomBar previews the highlighted aid item on the Pip-Boy's HP meter (its ghost fill reaches CurrentHPGain +
// SelectedItemHPGain), but InventoryUserUIUtils::GetItemHPGain counts only Stimpak effects: food, drink and any other
// healing over time previews nothing.
namespace fusionhud::pipboy::healpreview {
namespace {
void* original{};

// OG's is void; AE's leaves the gain in xmm0, so it is returned too (callers that ignore it lose nothing).
double GetItemHPGain(const RE::InventoryUserUIInterfaceEntry& entry, Scaleform::GFx::Value& data)
{
    float gain = 0;
    auto* inventory = RE::BGSInventoryInterface::GetSingleton();
    auto* player = RE::PlayerCharacter::GetSingleton();
    const auto* values = RE::ActorValue::GetSingleton();
    const auto* stack = inventory ? inventory->RequestInventoryItem(entry.invHandle.id) : nullptr;
    if (auto* item = stack && stack->object ? stack->object->As<RE::AlchemyItem>() : nullptr; item && player && values && values->health) {
        const float current = player->GetActorValue(*values->health);
        const float maximum = current - player->GetModifier(RE::ACTOR_VALUE_MODIFIER::kDamage, *values->health);
        gain = heal::PreviewGain(heal::Healing(*item, *player, maximum, true), current, maximum);
    }
    data.SetMember("SelectedItemHPGain", Scaleform::GFx::Value{gain});
    return gain;
}
}

void Install()
{
    if (original) return;
    if (fusionframework::hooks::Install({ids::HealPreview::GetItemHPGain, reinterpret_cast<void*>(&GetItemHPGain), &original}, "heal preview"))
        spdlog::info("Pip-Boy: the HP bar previews every healing effect of the highlighted item");
}
}
