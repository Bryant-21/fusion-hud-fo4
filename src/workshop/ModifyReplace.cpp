#include "pch.h"
#include "workshop/ModifyReplace.h"
#include "workshop/Pieces.h"
#include "workshop/core/ReplaceRules.h"
#include "GameIDs.h"
#include "fusionframework/Api.h"
#include "fusionframework/contracts/B21Stash.h"

#include <RE/B/bhkWorld.h>
#include <RE/E/ExtraLinkedRefChildren.h>
#include <RE/E/ExtraPowerLinks.h>
#include <RE/W/Workshop.h>
#include <mutex>

namespace fusionhud::workshop::modify::replace {
namespace {
struct Transaction {
    RE::ObjectRefHandle old;
    CatalogEntry candidate;
    RE::NiPoint3 position, angle, residual, lastGhost;
    PinTracker pin;
    float staging{};
    bool observed{};
};
std::optional<Transaction> current;
std::uint32_t replaced{};

std::mutex eyeMutex;
std::optional<std::pair<RE::NiPoint3, RE::NiPoint3>> eye;

void SetEye(std::optional<std::pair<RE::NiPoint3, RE::NiPoint3>> value)
{
    const std::lock_guard lock(eyeMutex);
    eye = std::move(value);
}

float Length(const RE::NiPoint3& point) { return std::sqrt(point.x * point.x + point.y * point.y + point.z * point.z); }

// Stock destroy deletes every attached wire unrefunded (FinishDestroyItem); snapped connections it re-makes.
bool Wired(RE::TESObjectREFR& ref)
{
    auto* links = ref.extraList ? ref.extraList->GetByType<RE::ExtraPowerLinks>() : nullptr;
    if (!links) return false;
    for (const auto& link : links->powerLinks) {
        const auto* other = RE::TESForm::GetFormByID<RE::TESObjectREFR>(link.formID);
        const auto* base = other ? other->GetObjectReference() : nullptr;
        if (base && base->GetFormType() == RE::ENUM_FORM_ID::kBNDS) return true;
    }
    return false;
}

bool Stacked(RE::TESObjectREFR& ref)
{
    static auto* keyword = RE::TESForm::GetFormByID<RE::BGSKeyword>(0x1C5EDD);  // WorkshopStackedItemParentKEYWORD
    auto* children = ref.extraList ? ref.extraList->GetByType<RE::ExtraLinkedRefChildren>() : nullptr;
    if (!keyword || !children) return false;
    for (const auto& child : children->linkedChildren) {
        const auto stacked = child.keyword == keyword ? child.REFR.get() : nullptr;
        if (stacked && !stacked->IsDisabled()) return true;
    }
    return false;
}

bool PlacementValid()
{
    static REL::Relocation<std::uint8_t*> status{ids::Workshop::ExternalPlacementStatus};
    return static_cast<RE::Workshop::PlacementStatusValue>(*status) == RE::Workshop::PlacementStatusValue::kValidPlacement;
}

float MaxPushDistance()
{
    auto* settings = RE::GameSettingCollection::GetSingleton();
    const auto* setting = settings ? settings->GetSetting("fMaxPushAwayDistance") : nullptr;
    return setting && setting->GetType() == RE::Setting::SETTING_TYPE::kFloat ? setting->GetFloat() : 0;
}

// The ghost's bound centre sits this far from its reference, which stock placement puts at the pinned point.
RE::NiPoint3 BoundOffset(RE::TESObjectREFR& ref)
{
    const auto* root = ref.Get3D();
    return root ? root->worldBound.center - root->world.translate : RE::NiPoint3{};
}

void Finish(bool success, std::string_view reason)
{
    if (!current) return;
    SetEye(std::nullopt);
    const auto old = current->old.get();
    if (!success && old) {
        // Stock grab takes the collision away the same way and gives it back with MakeReferenceStatic.
        static REL::Relocation<void (*)(RE::TESObjectREFR&)> restore{ids::Workshop::MakeReferenceStatic};
        restore(*old);
    }
    spdlog::info("workshop: replace {:08X} with {} {}: {}", old ? old->GetFormID() : 0, current->candidate.label,
        success ? "done" : "failed", reason);
    current.reset();
    engine::SetModifyMode(true, false);
}

void Commit()
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    auto old = current->old.get();
    auto ghost = RE::Workshop::GetCurrentPlacementItemData()->placementItem.get();
    if (!player || !old || !ghost) return Finish(false, "the old object or the replacement is gone");
    const RE::Workshop::ContextData context(player);
    if (!RE::Workshop::PlaceCurrentReference(context)) return Finish(false, "the workshop refused to place the replacement");
    replaced = ghost->GetFormID();
    static REL::Relocation<void (*)(const RE::Workshop::ContextData&, RE::NiPointer<RE::TESObjectREFR>&, void*)> scrap{
        RE::ID::Workshop::ScrapReference};
    scrap(context, old, nullptr);
    Finish(true, std::format("placed {:08X}", replaced));
}
}

std::string Refusal(RE::TESObjectREFR& ref)
{
    static REL::Relocation<bool (*)(const RE::TESObjectREFR&, bool)> canScrap{ids::Workshop::WorkshopCanScrapRef};
    static const auto* stash = fusionframework::api::Find<B21Stash_Api>(kB21StashApi);
    return std::string(ReplaceRefusal({.actor = ref.GetFormType() == RE::ENUM_FORM_ID::kACHR,
        .workbench = &ref == Workbench(), .sharedStorage = FUSIONFRAMEWORK_API_HAS(stash, isStashMember) && stash->isStashMember(&ref),
        .wired = Wired(ref), .stacked = Stacked(ref), .scrappable = canScrap(ref, false)}));
}

bool Begin(std::uint32_t target, const CatalogEntry& candidate, std::string& failure)
{
    const RE::NiPointer<RE::TESObjectREFR> old(RE::TESForm::GetFormByID<RE::TESObjectREFR>(target));
    auto* player = RE::PlayerCharacter::GetSingleton();
    auto* root = old ? old->Get3D() : nullptr;
    if (current) failure = "a replacement is already running";
    else if (!old || !root || !player) failure = "the object is gone";
    else if (engine::EditingObject() || !engine::ModifyMode()) failure = "the workshop is busy";
    else if (const auto refusal = Refusal(*old); !refusal.empty()) failure = refusal;
    else if (!AvailableCount(candidate)) failure = "not enough materials";
    else if (!(engine::Budget() < 1)) failure = "the workshop budget is full";
    if (!failure.empty()) return false;
    // Stock placement holds a new ghost on the eye's line, at least twice its radius away, so the workshop looks at the
    // old object's centre from that far along the current view.
    RE::NiPoint3 origin, direction;
    player->GetEyeVector(origin, direction, false);
    const auto centre = root->worldBound.center;
    auto toward = centre - origin;
    if (const auto length = Length(toward); length > 1) direction = toward / length;
    const auto distance = PinDistance(root->worldBound.fRadius, MaxPushDistance());
    SetEye(std::pair{centre - direction * distance, direction});
    current = Transaction{.old = old->GetHandle(), .candidate = candidate, .position = old->GetPosition(), .angle = old->data.angle};
    RE::bhkWorld::RemoveObjects(root, true, false);
    if (!StageReplacement(candidate)) {
        failure = "the workshop could not make the replacement";
        Finish(false, failure);
        return false;
    }
    spdlog::info("workshop: replacing {:08X} with {}", target, candidate.label);
    return true;
}

void Tick(float seconds)
{
    if (!current) return;
    auto& swap = *current;
    auto* player = RE::PlayerCharacter::GetSingleton();
    const auto old = swap.old.get();
    if (!player || !old) return Finish(false, "the old object is gone");
    const auto ghost = RE::Workshop::GetCurrentPlacementItemData()->placementItem.get();
    const auto* object = FormOf(swap.candidate.object);
    if (!ghost || engine::ModifyMode() || ghost->GetObjectReference() != object) {
        swap.staging += seconds;
        if (swap.staging > 0.5F) Finish(false, "the workshop did not make the replacement");
        return;
    }
    const auto location = ghost->GetPosition();
    const auto error = swap.position - location;
    switch (swap.pin.Step(PlacementValid(), Length(error), YawError(ghost->data.angle.z, swap.angle.z), seconds)) {
    case PinVerdict::Commit: return Commit();
    case PinVerdict::Fail:
        return Finish(false, std::format("the replacement did not settle on the old spot ({:.1f} units off, {})",
            Length(error), PlacementValid() ? "valid" : "invalid placement"));
    case PinVerdict::Wait: break;
    }
    // Recentred items offset their reference from the bound centre another way; the residual learns it, once per
    // stock update.
    if (swap.observed && Length(location - swap.lastGhost) > 0.01F) swap.residual += error;
    swap.observed = true;
    swap.lastGhost = location;
    const RE::Workshop::ContextData context(player);
    const auto aim = swap.position + BoundOffset(*ghost) + swap.residual;
    static REL::Relocation<void (*)(const RE::NiPoint3&, const RE::Workshop::ContextData&)> pin{ids::Workshop::UpdatePlacementItemTransl};
    pin(aim, context);
    static REL::Relocation<float*> rotation{ids::Workshop::ItemZRotation};
    *rotation = swap.angle.z - context.zAngle;
}

void Abort(std::string_view reason) { Finish(false, reason); }

bool Active() { return current.has_value(); }

std::uint32_t TakeReplaced() { return std::exchange(replaced, 0); }

bool PinnedEye(RE::NiPoint3& origin, RE::NiPoint3& direction)
{
    const std::lock_guard lock(eyeMutex);
    if (!eye) return false;
    origin = eye->first;
    direction = eye->second;
    return true;
}
}
