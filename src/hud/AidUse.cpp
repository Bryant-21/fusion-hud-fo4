#include "pch.h"
#include "hud/AidUse.h"
#include "core/AidUseRules.h"
#include "core/HintBarMirror.h"
#include "GameIDs.h"
#include "hud/Settings.h"
#include "hud/UiText.h"
#include "pipboy/Parts.h"
#include "fusionframework/ActivateChoices.h"
#include "fusionframework/InputHandlers.h"
#include "fusionui/Abi.h"
#include "fusionui/Keybindings.h"

#include <RE/A/ActorEquipManager.h>

namespace fusionhud::aiduse {
    namespace activatechoices = fusionframework::activatechoices;
    namespace {
        bool Enabled() { return settings::Effective()->GetBool("AidUse", "bEnabled", true); }

        RE::AlchemyItem* AidOf(const RE::TESObjectREFR* reference) {
            const auto* base = reference ? reference->GetObjectReference() : nullptr;
            return base ? const_cast<RE::TESBoundObject*>(base)->As<RE::AlchemyItem>() : nullptr;
        }

        bool Grabbing(const RE::PlayerCharacter& player) { return player.grabType != RE::PlayerCharacter::GrabbingType::kNone; }

        RE::NiPointer<RE::TESObjectREFR> ActivatePick() {
            static REL::Relocation<void**> caster{ids::ViewCaster::Singleton};
            static REL::Relocation<RE::ObjectRefHandle* (*)(void*, RE::ObjectRefHandle*)> pick{ids::ViewCaster::QActivatePickRef};
            if (!*caster) return {};
            RE::ObjectRefHandle handle;
            return pick(*caster, &handle)->get();
        }

        std::optional<std::uint32_t> FirstStack(RE::PlayerCharacter& player, const RE::AlchemyItem* item) {
            if (!player.inventoryList) return std::nullopt;
            const RE::BSAutoReadLock lock{player.inventoryList->rwLock};
            for (const auto& entry : player.inventoryList->data) {
                if (entry.object != item) continue;
                std::uint32_t id{};
                for (auto* stack = entry.stackData.get(); stack; stack = stack->nextStack.get(), ++id)
                    if (stack->count > 0) return id;
            }
            return std::nullopt;
        }

        // Game thread.
        bool OnReadyWeapon(void* handler, RE::ButtonEvent& event) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto& weapon = *static_cast<const RE::ReadyWeaponHandler*>(handler);
            if (!player || !activatechoices::IsSecondPrompt(event) || !UsesOnRelease({.value = event.value, .heldSecs = event.heldDownSecs, .actionTaken = weapon.actionTaken,
                                           .inQuickContainer = weapon.inQuickContainer, .grabbing = Grabbing(*player)}))
                return false;
            const auto pick = ActivatePick();
            auto* item = AidOf(pick.get());
            if (!item || !Enabled()) return false;
            const auto before = player->GetInventoryObjectCount(item);
            static REL::Relocation<bool (*)(RE::PlayerCharacter*)> take{ids::PlayerCharacter::ActivatePickRef};
            take(player);
            // A refused take (owner, script) still spends the press, as the holotape's does.
            if (player->GetInventoryObjectCount(item) <= before) return true;
            const auto stack = FirstStack(*player, item);
            if (auto* equip = RE::ActorEquipManager::GetSingleton(); stack && equip)
                equip->EquipObject(player, RE::BGSObjectInstance{item, nullptr}, *stack, 1, nullptr, false, false, true, false, false);
            return true;
        }
    }

    void Install() {
        activatechoices::AddReadyWeaponPrompt([](RE::TESObjectREFR& picked) { return AidOf(&picked) && Enabled(); });
        if (fusionframework::input::AddButtonHandler(fusionframework::input::Button::kReadyWeapon, 0, &OnReadyWeapon))
            spdlog::info("aid use: R on a loose aid item uses it");
        else
            spdlog::error("aid use: ReadyWeapon handler unavailable");
    }

    std::optional<fusionui::screens::hud::RolloverHint> Hint(const RE::TESObjectREFR* reference) {
        const auto* player = RE::PlayerCharacter::GetSingleton();
        const auto* item = AidOf(reference);
        if (!item || !player || Grabbing(*player) || !Enabled()) return std::nullopt;
        const int key = activatechoices::SecondPromptKey(false), pad = activatechoices::SecondPromptKey(true);
        if (!key && !pad) return std::nullopt;
        std::string action;
        switch (VerbOf(pipboy::itemclass::FactsOf(item))) {
        case Verb::kEat: action = i18n::Text("$FusionHUD_AidEat", "Eat"); break;
        case Verb::kDrink: action = i18n::Text("$FusionHUD_AidDrink", "Drink"); break;
        case Verb::kUse: action = i18n::Text("$FusionHUD_AidUse", "Use"); break;
        }
        return fusionui::screens::hud::RolloverHint{fusionui::keys::KeyName(fusionui::keys::FromKeyCode(key)) + ")", std::move(action),
                                                    hintbar::NamedPad(fusionui::keys::PadHintName(pad))};
    }
}
