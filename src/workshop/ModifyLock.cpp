#include "pch.h"
#include "workshop/ModifyLock.h"
#include "workshop/Pieces.h"
#include "workshop/WorkshopPull.h"
#include "GameIDs.h"
#include "fusionframework/Api.h"
#include "fusionframework/contracts/B21Stash.h"

#include <RE/B/BGSOpenCloseForm.h>
#include <RE/E/ExtraTeleport.h>
#include <RE/R/REFR_LOCK.h>
#include <RE/T/TESObjectDOOR.h>
#include <RE/W/Workshop.h>

namespace fusionhud::workshop::modify::lock {
namespace {
using Activate = bool (*)(RE::TESBoundObject*, RE::TESObjectREFR*, RE::TESObjectREFR*, RE::TESBoundObject*, std::int32_t);
using Scrap = RE::BSScrapArray<RE::BSTTuple<RE::TESBoundObject*, std::uint32_t>>;
using Costs = RE::BSTArray<RE::BSTTuple<RE::TESForm*, RE::BGSTypedFormValuePair::SharedVal>>;
Activate originalContainer{}, originalDoor{};
constexpr auto kLocked = std::to_underlying(RE::REFR_LOCK::Flags::kLocked);
constexpr auto kLeveled = std::to_underlying(RE::REFR_LOCK::Flags::kLeveled);
constexpr std::int8_t kAutomaticDoor = 0x2;

int LockLevel(RE::REFR_LOCK& lock, RE::TESObjectREFR& ref)
{
    const auto level = std::to_underlying(lock.GetLockLevel(&ref));
    return IsWorkshopLock(level, (lock.flags & kLeveled) != 0, lock.key != nullptr) ? level : kNoLock;
}

// Settlements come with locked doors and containers of their own, so only pieces the player built take our locks.
bool Owned(RE::TESObjectREFR& ref)
{
    static auto* keyword = RE::TESForm::GetFormByID<RE::BGSKeyword>(0x054BA6);  // WorkshopItemKeyword
    return keyword && ref.GetLinkedRef(keyword) && ref.IsCreated();
}

RE::REFR_LOCK* OwnedLock(RE::TESObjectREFR* ref)
{
    auto* lock = ref ? ref->GetLock() : nullptr;
    if (!lock || LockLevel(*lock, *ref) == kNoLock) return nullptr;
    return Owned(*ref) ? lock : nullptr;
}

LockAccess Access(RE::REFR_LOCK* lock, RE::TESObjectREFR* activator)
{
    return OwnerLockAccess(lock, lock && lock->flags & kLocked, activator && activator == RE::PlayerCharacter::GetSingleton());
}

// B21_Stash's shared storage keeps its own access rules.
bool SharedStorage(RE::TESObjectREFR& ref)
{
    static const auto* api = fusionframework::api::Find<B21Stash_Api>(kB21StashApi);
    return FUSIONFRAMEWORK_API_HAS(api, isStashMember) && api->isStashMember(&ref);
}

bool ActivateContainer(RE::TESBoundObject* form, RE::TESObjectREFR* target, RE::TESObjectREFR* activator, RE::TESBoundObject* object,
    std::int32_t count)
{
    auto* lock = OwnedLock(target);
    switch (Access(lock, activator)) {
    case LockAccess::Refuse: return false;
    case LockAccess::Owner: {
        // Stock opens an unlocked container without touching its lock, so it stays locked through the visit.
        lock->flags &= ~kLocked;
        const bool opened = originalContainer(form, target, activator, object, count);
        lock->flags |= kLocked;
        return opened;
    }
    case LockAccess::Stock: break;
    }
    return originalContainer(form, target, activator, object, count);
}

bool ActivateDoor(RE::TESBoundObject* form, RE::TESObjectREFR* target, RE::TESObjectREFR* activator, RE::TESBoundObject* object,
    std::int32_t count)
{
    auto* lock = OwnedLock(target);
    const auto access = Access(lock, activator);
    if (access == LockAccess::Refuse) return false;
    // Stock unlocks a door on every activation (its tail), so the owner's opening only skips the lock check first.
    if (access == LockAccess::Owner) lock->flags &= ~kLocked;
    const bool result = originalDoor(form, target, activator, object, count);
    // The door locks again as it closes, whoever closed it: the player, an NPC or a script's SetOpen.
    lock = OwnedLock(target);
    if (lock && !(lock->flags & kLocked) && DoorShut(std::to_underlying(RE::BGSOpenCloseForm::GetOpenState(target)))) {
        lock->SetLocked(true);
        target->AddLockChange();
    }
    return result;
}

bool Free()
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    return RE::Workshop::FreeBuild() || (player && player->IsGodMode());
}

RE::NiPointer<RE::TESObjectREFR> SharedContainer()
{
    static REL::Relocation<RE::ObjectRefHandle*> handle{ids::Workshop::SharedWorkshopContainer};
    return handle->get();
}

bool HasRequiredItems(const RE::BGSConstructibleObject& recipe, RE::TESObjectREFR& container, Scrap& used)
{
    static REL::Relocation<bool (*)(const RE::BGSConstructibleObject*, RE::TESObjectREFR&, Scrap*, bool)> query{
        ids::Workshop::RefHasRequiredItems};
    return query(&recipe, container, &used, false);
}

// PlaceCurrentReference's spend: the workshop's own containers first, then its supply line and the player.
bool Spend(const RE::BGSConstructibleObject* recipe, RE::TESObjectREFR& workshop)
{
    if (Free() || !recipe || !recipe->requiredItems) return true;
    const auto container = SharedContainer();
    Scrap used;
    if (!container || !HasRequiredItems(*recipe, *container, used)) return false;
    static REL::Relocation<void (*)(Costs*, Scrap&, RE::TESObjectREFR&, bool)> giveChange{ids::Workshop::GiveSpareChangeToPlayer};
    static REL::Relocation<void (*)(RE::TESBoundObject*, std::uint32_t)> remove{ids::Workshop::RemoveItemFromWorkshopContainers};
    static REL::Relocation<void (*)()> refill{ids::Workshop::RefillSharedWorkshopContainer};
    giveChange(recipe->requiredItems, used, workshop, false);
    for (const auto& item : used) remove(item.first, item.second);
    refill();
    return true;
}

std::string LevelName(int level)
{
    static constexpr std::array<std::pair<const char*, const char*>, 4> names{{{"sLockLevelNameEasy", "Novice"},
        {"sLockLevelNameAverage", "Advanced"}, {"sLockLevelNameHard", "Expert"}, {"sLockLevelNameVeryHard", "Master"}}};
    const auto& [setting, fallback] = names[level];
    auto* settings = RE::GameSettingCollection::GetSingleton();
    const auto* found = settings ? settings->GetSetting(setting) : nullptr;
    return found && found->GetType() == RE::Setting::SETTING_TYPE::kString && !found->GetString().empty() ?
        std::string(found->GetString()) : fallback;
}

// A lock stores the top of its level's range, which GetLockLevel maps back.
std::uint8_t LevelValue(int level)
{
    static constexpr std::array<std::pair<const char*, int>, 4> values{{{"iLockLevelMaxEasy", 25},
        {"iLockLevelMaxAverage", 50}, {"iLockLevelMaxHard", 75}, {"iLockLevelMaxVeryHard", 100}}};
    const auto& [setting, fallback] = values[level];
    auto* settings = RE::GameSettingCollection::GetSingleton();
    const auto* found = settings ? settings->GetSetting(setting) : nullptr;
    return static_cast<std::uint8_t>(found && found->GetType() == RE::Setting::SETTING_TYPE::kInt ? found->GetInt() : fallback);
}
}

void Install()
{
    if (originalContainer) return;
    REL::Relocation<std::uintptr_t> containers{RE::VTABLE::TESObjectCONT[0]}, doors{RE::VTABLE::TESObjectDOOR[0]};
    ArmAndWrite(containers, 0x40, originalContainer, &ActivateContainer);
    ArmAndWrite(doors, 0x40, originalDoor, &ActivateDoor);
}

std::string Refusal(RE::TESObjectREFR& ref)
{
    const auto* base = ref.GetObjectReference();
    const auto* door = base ? base->As<RE::TESObjectDOOR>() : nullptr;
    auto* lock = ref.GetLock();
    const auto refusal = LockRefusal({.container = base && base->Is(RE::ENUM_FORM_ID::kCONT), .door = door != nullptr,
        .teleport = door && ref.extraList && ref.extraList->GetByType<RE::ExtraTeleport>(),
        .automatic = door && (door->flags & kAutomaticDoor),
        .openable = !door || RE::BGSOpenCloseForm::GetOpenState(&ref) != RE::BGSOpenCloseForm::OPEN_STATE::kNone,
        .workbench = &ref == Workbench(), .sharedStorage = SharedStorage(ref),
        .foreignLock = lock && LockLevel(*lock, ref) == kNoLock});
    if (!refusal.empty()) return refusal;
    // A lock that OwnedLock would not recognise would lock the player out of it.
    return Owned(ref) ? std::string() : fusionhud::i18n::Text("$FusionHUD_NotBuiltHere", "not built at this workshop");
}

std::string Describe(RE::TESObjectREFR& ref)
{
    auto* lock = ref.GetLock();
    const auto refusal = Refusal(ref);
    const int level = lock ? std::to_underlying(lock->GetLockLevel(&ref)) : kNoLock;
    return LockStateText(lock && lock->flags & kLocked, level, lock && lock->key, level >= 0 && level <= 3 ? LevelName(level) : std::string(),
                         refusal.empty() ? fusionhud::i18n::Text("$FusionHUD_NotLocked", "Not locked") : refusal);
}

int Level(RE::TESObjectREFR& ref)
{
    auto* lock = ref.GetLock();
    return lock ? LockLevel(*lock, ref) : kNoLock;
}

std::string Label(std::size_t option)
{
    if (option >= kLockLevels.size()) return {};
    if (kLockLevels[option] != kNoLock) return LevelName(kLockLevels[option]);
    return fusionhud::i18n::Text("$FusionHUD_RemoveLockCaps", "REMOVE LOCK");
}

const RE::BGSConstructibleObject* Recipe(std::size_t option)
{
    return option < kLockLevels.size() ? static_cast<const RE::BGSConstructibleObject*>(pull::workshop::LockRecipe(kLockLevels[option])) : nullptr;
}

bool Affordable(std::size_t option)
{
    if (option >= kLockLevels.size()) return false;
    const auto* recipe = Recipe(option);
    if (kLockLevels[option] == kNoLock || Free() || !recipe || !recipe->requiredItems) return true;
    const auto container = SharedContainer();
    Scrap used;
    return container && HasRequiredItems(*recipe, *container, used);
}

bool Apply(std::uint32_t target, std::size_t option, std::string& failure)
{
    const RE::NiPointer<RE::TESObjectREFR> ref(RE::TESForm::GetFormByID<RE::TESObjectREFR>(target));
    auto* workshop = Workbench();
    if (!ref || !workshop) failure = "the object is gone";
    else if (engine::EditingObject() || !engine::ModifyMode()) failure = "the workshop is busy";
    else if (const auto refusal = Refusal(*ref); !refusal.empty()) failure = refusal;
    else if (!LockOptionApplies(option, Level(*ref))) failure = "it already has that lock";
    else if (kLockLevels[option] != kNoLock && !Spend(Recipe(option), *workshop)) failure = "not enough materials";
    if (!failure.empty()) {
        RE::UIUtils::PlayMenuSound("UIWorkshopModeItemPutDownFail");
        return false;
    }
    const auto level = kLockLevels[option];
    if (level == kNoLock) {
        static REL::Relocation<void (*)(RE::TESObjectREFR*)> removeLock{ids::Workshop::RemoveLock};
        removeLock(ref.get());
        RE::UIUtils::PlayMenuSound("UIWorkshopModeLockRemove");
    } else {
        // As Papyrus Lock does: an open object closes first.
        const auto state = RE::BGSOpenCloseForm::GetOpenState(ref.get());
        if (state == RE::BGSOpenCloseForm::OPEN_STATE::kOpen || state == RE::BGSOpenCloseForm::OPEN_STATE::kOpening)
            RE::BGSOpenCloseForm::SetOpenState(ref.get(), false, true);
        static REL::Relocation<RE::REFR_LOCK* (*)(RE::TESObjectREFR*)> addLock{ids::Workshop::AddLock};
        auto* lock = ref->GetLock();
        if (!lock) lock = addLock(ref.get());
        lock->baseLevel = LevelValue(level);
        lock->key = nullptr;
        lock->flags = kLocked;
        lock->numTries = 0;
        ref->AddLockChange();
        RE::UIUtils::PlayMenuSound("UIWorkshopModeLockApply");
    }
    ref->SetAltered(true);
    spdlog::info("workshop: lock {:08X}: {}", target, Label(option));
    return true;
}
}
