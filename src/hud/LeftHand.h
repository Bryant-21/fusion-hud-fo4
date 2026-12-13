#pragma once

#include <RE/Fallout.h>

#include <utility>

namespace fusionhud {
    // Slot bits (equip index + 1) say 2 only for a second copy of the right hand's weapon; a different weapon put there
    // by FusionFramework's lefthand::Equip keeps 1, so a stack also counts when the left hand holds its form and the
    // right hand does not. Two alike in both hands are one row and may be one stack: the row counts then.
    inline bool InLeftHand(const RE::TESBoundObject* object, const RE::BGSInventoryItem::Stack& stack) {
        const auto slot = stack.flags.underlying() & std::to_underlying(RE::BGSInventoryItem::Stack::Flag::kSlotMask);
        if (slot == 2) return true;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!slot || !player || !player->currentProcess) return false;
        RE::BGSObjectInstance left{nullptr, nullptr}, right{nullptr, nullptr};
        player->GetEquippedItem(&left, RE::BGSEquipIndex{1});
        player->GetEquippedItem(&right, RE::BGSEquipIndex{0});
        return left.object == object && (right.object != object || left.instanceData == right.instanceData);
    }

    inline bool LeftHandFull() {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !player->currentProcess) return false;
        RE::BGSObjectInstance left{nullptr, nullptr};
        player->GetEquippedItem(&left, RE::BGSEquipIndex{1});
        return left.object && left.object->Is(RE::ENUM_FORM_ID::kWEAP);
    }
}
