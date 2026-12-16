#include "pch.h"
#include "workshop/ModifyBlueprint.h"
#include "workshop/Pieces.h"
#include "workshop/core/ReplaceRules.h"
#include "GameIDs.h"
#include "hud/UiText.h"
#include "fusionframework/Api.h"
#include "fusionframework/WorkshopJournal.h"
#include "fusionframework/contracts/B21Stash.h"

#include <RE/B/BSVisit.h>
#include <RE/B/bhkNPCollisionObject.h>
#include <RE/E/ExtraLinkedRefChildren.h>
#include <RE/N/NiUpdateData.h>
#include <RE/W/Workshop.h>
#include <mutex>

namespace fusionhud::workshop::modify::blueprint {
namespace {
constexpr std::uint32_t kSaveTag = 'WBPS';
constexpr std::uint32_t kRecordVersion = 1;
// 50 blueprints of 100 pieces stay far under this: a longer record is damaged, too long to allocate or keep.
constexpr std::uint32_t kMaxRecordBytes = 16u << 20;

std::mutex mutex;
BlueprintLibrary library;
// A record that failed to load is written back unchanged, never replaced.
std::optional<std::pair<unsigned, std::string>> unreadable;

std::vector<RE::ObjectRefHandle> selection;
std::vector<std::uint32_t> highlighted;

struct Proxy {
    std::size_t piece{};
    RE::ObjectRefHandle ref;
    RE::NiAVObject* collisionless{};
};
std::uint64_t previewID{};
std::vector<Proxy> proxies;
std::vector<Placement> targets;

struct Commit {
    std::vector<CatalogEntry> entries;
    std::vector<Placement> targets;
    std::vector<RE::ObjectRefHandle> placed;
    std::size_t next{1};
    bool staged{};
    float staging{};
    PinTracker pin;
    RE::NiPoint3 residual, lastGhost;
    bool observed{};
    // Set for PlaceAt: told the outcome instead of selecting the pivot's recipe again.
    PlaceDone done;
    bool wasModify{};
    std::optional<CatalogEntry> after;
};
std::optional<Commit> commit;

std::mutex eyeMutex;
std::optional<std::pair<RE::NiPoint3, RE::NiPoint3>> eye;

void SetEye(std::optional<std::pair<RE::NiPoint3, RE::NiPoint3>> value)
{
    const std::lock_guard lock(eyeMutex);
    eye = std::move(value);
}

float Length(const RE::NiPoint3& point) { return std::sqrt(point.x * point.x + point.y * point.y + point.z * point.z); }
RE::NiPoint3 Point(const Vec3& v) { return {v.x, v.y, v.z}; }
Vec3 Vector(const RE::NiPoint3& p) { return {p.x, p.y, p.z}; }
Placement PlacementOf(const RE::TESObjectREFR& ref) { return {Vector(ref.data.location), Vector(ref.data.angle)}; }

RE::BGSKeyword* WorkshopItemKeyword() { return RE::TESForm::GetFormByID<RE::BGSKeyword>(0x054BA6); }

std::string_view Placed(RE::TESObjectREFR& ref)
{
    auto* workshop = Workbench();
    if (!workshop || !WorkshopItemKeyword()) return "no workshop";
    if (ref.IsDisabled() || ref.IsDeleted() || !ref.parentCell || !ref.parentCell->IsAttached()) return "not loaded";
    if (ref.GetLinkedRef(WorkshopItemKeyword()) != workshop) return "not part of this workshop";
    if (!RE::Workshop::IsLocationWithinBuildableArea(*workshop, ref.GetPosition())) return "outside the build area";
    return {};
}

const CatalogEntry* EntryFor(const RE::TESObjectREFR& ref, const Catalog& catalog)
{
    const auto object = Identity(ref.GetObjectReference());
    const CatalogEntry* unknown{};
    for (const auto at : Positions(catalog.byObject, object)) {
        const auto& entry = catalog.entries[at];
        if (!entry.placementSupported || entry.recipe.plugin.empty()) continue;
        if (Known(entry)) return &entry;
        if (!unknown) unknown = &entry;
    }
    return unknown;
}

Footprint FootprintOf(const RE::TESObjectREFR& ref)
{
    const auto* base = ref.GetObjectReference();
    std::array<std::int16_t, 6> bounds{};
    if (base) {
        const auto& [min, max] = base->boundData;
        bounds = {min.x, min.y, min.z, max.x, max.y, max.z};
    }
    return WorldFootprint(PlacementOf(ref), bounds, ref.refScale / 100.0F);
}

std::vector<RE::NiPointer<RE::TESObjectREFR>> Candidates(const Catalog& catalog)
{
    std::vector<RE::NiPointer<RE::TESObjectREFR>> result;
    auto* workshop = Workbench();
    auto* keyword = WorkshopItemKeyword();
    auto* children = workshop && workshop->extraList ? workshop->extraList->GetByType<RE::ExtraLinkedRefChildren>() : nullptr;
    if (!keyword || !children) return result;
    for (const auto& child : children->linkedChildren) {
        if (child.keyword != keyword) continue;
        auto ref = child.REFR.get();
        if (ref && Refusal(*ref, catalog).empty()) result.push_back(std::move(ref));
    }
    return result;
}

std::vector<RE::NiPointer<RE::TESObjectREFR>> Live()
{
    std::vector<RE::NiPointer<RE::TESObjectREFR>> result;
    std::erase_if(selection, [&](const auto& handle) {
        auto ref = handle.get();
        if (!ref || ref->IsDeleted() || ref->IsDisabled()) return true;
        result.push_back(std::move(ref));
        return false;
    });
    return result;
}

void Add(std::span<const RE::NiPointer<RE::TESObjectREFR>> refs)
{
    for (const auto& ref : refs)
        if (selection.size() < kMaxBlueprintPieces &&
            std::ranges::none_of(selection, [&](const auto& handle) { return handle.get() == ref; }))
            selection.push_back(ref->GetHandle());
}

// The workshop's own highlight: one VATS effect target per object, as the engine's group move calls
// SetHightlightedItem for each member. Update highlights its ghost only while no target is set, and a new pick, a new
// ghost or a scrap clears them all (VatsEffectControl::Disable(true)), so a cleared set is shown again next frame.
class Highlight {
public:
    // `restore` is what the workshop itself highlighted, given back when the last object leaves the set.
    void Show(std::vector<RE::NiAVObject*> objects, RE::NiAVObject* restore = nullptr)
    {
        std::erase(objects, nullptr);
        if (objects == shown_ && Count() == shown_.size()) return;
        const bool owned = !shown_.empty();
        Clear();
        if (objects.empty()) {
            // A Modify pick is highlighted once, when it changes, so the workshop wouldn't put it back.
            if (owned && restore) Add(restore);
            return;
        }
        static REL::Relocation<void (*)(bool, bool)> enable{ids::Workshop::VatsEnable};
        enable(false, true);
        for (auto* object : objects) Add(object);
        shown_ = std::move(objects);
    }
    void Clear()
    {
        if (shown_.empty()) return;
        static REL::Relocation<void (*)()> clear{ids::Workshop::VatsClearTargets};
        clear();
        shown_.clear();
    }
private:
    static std::size_t Count()
    {
        // VatsEffectControl::Targets is a BSTArray; its size sits at +0x10.
        static REL::Relocation<std::uintptr_t> vatsTargets{ids::Workshop::VatsTargets};
        return *reinterpret_cast<const std::uint32_t*>(vatsTargets.address() + 0x10);
    }
    static void Add(RE::NiAVObject* object)
    {
        static REL::Relocation<void* (*)(void*, RE::NiAVObject*)> construct{ids::Workshop::VatsTargetConstruct};
        static REL::Relocation<void (*)(void*)> destroy{ids::Workshop::VatsTargetDestroy};
        static REL::Relocation<void (*)(void* const*)> add{ids::Workshop::VatsAddTarget};
        auto* memory = RE::malloc(kTargetSize);
        auto* target = memory ? construct(memory, object) : nullptr;
        if (!target) return;
        // As SetHightlightedItem: hold a reference across AddTarget, which keeps its own, and ignores a target without
        // geometry.
        auto* references = static_cast<volatile long*>(target);
        _InterlockedIncrement(references);
        add(&target);
        if (_InterlockedDecrement(references) == 0) {
            destroy(target);
            RE::free(target);
        }
    }
    static constexpr std::size_t kTargetSize = 0xA8;
    std::vector<RE::NiAVObject*> shown_;
};
Highlight highlight;

void DestroyProxies()
{
    for (auto& proxy : proxies)
        if (const auto ref = proxy.ref.get(); ref && !ref->IsDeleted()) {
            ref->Disable();
            ref->MarkAsDeleted();
        }
    proxies.clear();
    targets.clear();
}

std::optional<Blueprint> Previewed()
{
    const std::lock_guard lock(mutex);
    const auto* found = previewID ? FindBlueprint(library, previewID) : nullptr;
    return found ? std::optional(*found) : std::nullopt;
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

RE::NiPoint3 BoundOffset(RE::TESObjectREFR& ref)
{
    const auto* root = ref.Get3D();
    return root ? root->worldBound.center - root->world.translate : RE::NiPoint3{};
}

RE::NiPointer<RE::TESObjectREFR> PivotGhost(const Blueprint& blueprint)
{
    auto ghost = RE::Workshop::GetCurrentPlacementItemData()->placementItem.get();
    const auto* object = blueprint.pieces.empty() ? nullptr : FormOf(blueprint.pieces.front().object);
    return ghost && !engine::ModifyMode() && ghost->GetObjectReference() == object ? ghost : nullptr;
}

// Every piece's recipe at once, as one recipe asks PlaceCurrentReference's spend check: one engine pass over the summed
// requirements, junk and the supply line included. Stored copies are used first, free.
bool Affordable(std::span<const CatalogEntry* const> entries)
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (RE::Workshop::FreeBuild() || (player && player->IsGodMode())) return true;
    using Scrap = RE::BSScrapArray<RE::BSTTuple<RE::TESBoundObject*, std::uint32_t>>;
    using Costs = RE::BSTArray<RE::BSTTuple<RE::TESForm*, RE::BGSTypedFormValuePair::SharedVal>>;
    static REL::Relocation<std::uint32_t (*)(const RE::TESForm&)> getStored{ids::Workshop::GetStoredItemCount};
    std::vector<FormKey> objects;
    std::vector<std::pair<FormKey, std::uint32_t>> stored;
    for (const auto* entry : entries) {
        objects.push_back(entry->object);
        if (std::ranges::find(stored, entry->object, &std::pair<FormKey, std::uint32_t>::first) != stored.end()) continue;
        const auto* object = FormOf(entry->object);
        stored.emplace_back(entry->object, object ? getStored(*object) : 0);
    }
    const auto spend = PiecesToSpend(objects, stored);
    Costs total;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const auto* recipe = spend[i] ? FormOf<RE::BGSConstructibleObject>(entries[i]->recipe) : nullptr;
        if (!recipe || !recipe->requiredItems) continue;
        for (const auto& item : *recipe->requiredItems) {
            const auto found = std::ranges::find_if(total, [&](const auto& summed) { return summed.first == item.first; });
            if (found != total.end()) found->second.i += item.second.i;
            else total.push_back({item.first, item.second});
        }
    }
    if (total.empty()) return true;
    static REL::Relocation<RE::ObjectRefHandle*> handle{ids::Workshop::SharedWorkshopContainer};
    const auto container = handle->get();
    static REL::Relocation<bool (*)(Costs*, RE::TESObjectREFR&, Scrap*, bool)> query{ids::Workshop::RefHasRequiredItemsList};
    Scrap used;
    return container && query(&total, *container, &used, false);
}

std::string_view OutsideArea(std::span<const Placement> placements)
{
    auto* workshop = Workbench();
    if (!workshop) return "no workshop";
    for (const auto& placement : placements)
        if (!RE::Workshop::IsLocationWithinBuildableArea(*workshop, Point(placement.position))) return "outside the build area";
    return {};
}

void ShowProxies(const Blueprint& blueprint, const RE::TESObjectREFR& ghost)
{
    targets.clear();
    const auto pivot = PlacementOf(ghost);
    for (const auto& piece : blueprint.pieces) targets.push_back(PiecePlacement(pivot, piece));
    auto* cell = ghost.parentCell;
    auto* handler = RE::TESDataHandler::GetSingleton();
    // Creating every piece in one frame hitches, so a few appear each frame.
    std::size_t created{};
    for (std::size_t i = 1; i < blueprint.pieces.size(); ++i) {
        auto found = std::ranges::find(proxies, i, &Proxy::piece);
        if (found == proxies.end()) {
            if (created >= 8 || !cell || !handler) continue;
            auto* base = FormOf<RE::TESBoundObject>(blueprint.pieces[i].object);
            if (!base) continue;
            // As InitializePlacementReference makes the stock ghost: no scripts.
            RE::NEW_REFR_DATA data;
            data.object = base;
            data.location = Point(targets[i].position);
            data.direction = Point(targets[i].angle);
            data.interior = cell->IsInterior() ? cell : nullptr;
            data.world = cell->IsInterior() ? nullptr : cell->worldSpace;
            data.clearStillLoadingFlag = true;
            data.initializeScripts = false;
            const auto handle = handler->CreateReferenceAtLocation(data);
            if (!handle.get()) continue;
            ++created;
            proxies.push_back({i, handle});
            found = proxies.end() - 1;
        }
        const auto ref = found->ref.get();
        if (!ref) continue;
        ref->SetLocationOnReference(Point(targets[i].position));
        ref->SetAngleOnReference(Point(targets[i].angle));
        if (auto* root = ref->Get3D()) {
            // A preview piece must not block the ghost or the player.
            if (root != found->collisionless) {
                RE::BSVisit::TraverseScenegraphCollision(root, [](RE::bhkNPCollisionObject* collision) {
                    collision->RemoveFromWorld();
                    return RE::BSVisitControl::kContinue;
                });
                found->collisionless = root;
            }
            // The reference setters record the change for the save; they do not move loaded 3D.
            root->local.translate = Point(targets[i].position);
            root->local.rotate.FromEulerAnglesXYZ(Point(targets[i].angle));
            RE::NiUpdateData update;
            root->Update(update);
        }
    }
}

void Finish(bool success, std::string_view reason)
{
    if (!commit) return;
    SetEye(std::nullopt);
    auto* player = RE::PlayerCharacter::GetSingleton();
    std::size_t refunded{};
    if (!success && player) {
        // All or nothing: what this placement built goes back to the workshop as components.
        const RE::Workshop::ContextData context(player);
        static REL::Relocation<void (*)(const RE::Workshop::ContextData&, RE::NiPointer<RE::TESObjectREFR>&, void*)> scrap{
            RE::ID::Workshop::ScrapReference};
        for (auto& handle : std::views::reverse(commit->placed))
            if (auto ref = handle.get()) {
                scrap(context, ref, nullptr);
                ++refunded;
            }
    }
    spdlog::info("workshop: blueprint placement {}: {} ({} of {} pieces placed{})", success ? "done" : "failed", reason,
        commit->placed.size(), commit->entries.size(), success ? "" : std::format(", {} scrapped", refunded));
    RE::UIUtils::PlayMenuSound(success ? "UIWorkshopModeItemPutDownGeneric" : "UIWorkshopModeItemPutDownFail");
    auto finished = std::move(*commit);
    commit.reset();
    if (!finished.done) {
        SelectRecipe(finished.entries.front());
        fusionframework::workshop::journal::EndAction();
        return;
    }
    std::vector<std::uint32_t> refs;
    if (success)
        for (const auto& handle : finished.placed)
            if (const auto ref = handle.get()) refs.push_back(ref->GetFormID());
    // Stock placement leaves a ghost of the last piece in hand: put back what the player held, or nothing.
    if (finished.wasModify || !finished.after) engine::SetModifyMode(true, false);
    else SelectRecipe(*finished.after);
    finished.done(success, std::move(refs), std::string(reason));
}

void PlacePiece(RE::TESObjectREFR& ghost)
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    const auto& target = commit->targets[commit->next];
    if (!PlacementValid()) {
        // The engine's own group move checks the pieces after the first only against the build area (Update's
        // StackLocationsValid); a piece meeting its neighbour where it stood before reads as intersecting.
        if (const auto outside = OutsideArea(std::span(&target, 1)); !outside.empty()) return Finish(false, outside);
        static REL::Relocation<std::uint8_t*> status{ids::Workshop::ExternalPlacementStatus};
        *status = static_cast<std::uint8_t>(RE::Workshop::PlacementStatusValue::kValidPlacement);
    }
    const auto id = ghost.GetFormID();
    if (!player || !RE::Workshop::PlaceCurrentReference(RE::Workshop::ContextData(player)))
        return Finish(false, std::format("the workshop refused {}", commit->entries[commit->next].label));
    if (auto* placed = RE::TESForm::GetFormByID<RE::TESObjectREFR>(id)) commit->placed.push_back(placed->GetHandle());
    ++commit->next;
    commit->staged = false;
    SetEye(std::nullopt);
}

void Advance(float seconds)
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player) return Finish(false, "no player");
    if (commit->next >= commit->entries.size()) return Finish(true, "every piece placed");
    const auto& entry = commit->entries[commit->next];
    const auto& target = commit->targets[commit->next];
    if (!commit->staged) {
        if (!(engine::Budget() < 1)) return Finish(false, "the workshop budget is full");
        if (!AvailableCount(entry)) return Finish(false, std::format("not enough materials for {}", entry.label));
        SetEye(std::nullopt);
        SelectRecipe(entry);
        engine::RefreshSelectedPlacement(entry.placementSupported, false);
        // Stock placement holds a new ghost on the eye's line at least twice its radius away, so the workshop looks at
        // the piece's centre from that far along the current view, as Replace does.
        const auto* base = FormOf<RE::TESBoundObject>(entry.object);
        Vec3 centre{};
        float radius{64};
        if (base) {
            const auto& [min, max] = base->boundData;
            centre = RotateYaw({(min.x + max.x) / 2.0F, (min.y + max.y) / 2.0F, (min.z + max.z) / 2.0F}, target.angle.z);
            radius = Length({(max.x - min.x) / 2.0F, (max.y - min.y) / 2.0F, (max.z - min.z) / 2.0F});
        }
        const auto point = Point(target.position) + Point(centre);
        RE::NiPoint3 origin, direction;
        player->GetEyeVector(origin, direction, false);
        if (const auto toward = point - origin; Length(toward) > 1) direction = toward / Length(toward);
        SetEye(std::pair{point - direction * PinDistance(radius, MaxPushDistance()), direction});
        commit->staged = true;
        commit->staging = 0;
        commit->pin = {};
        commit->residual = {};
        commit->observed = false;
        return;
    }
    const auto ghost = RE::Workshop::GetCurrentPlacementItemData()->placementItem.get();
    const auto* object = FormOf(entry.object);
    if (!ghost || engine::ModifyMode() || ghost->GetObjectReference() != object || !ghost->Get3D()) {
        commit->staging += seconds;
        if (commit->staging > 1.0F) Finish(false, std::format("the workshop did not make {}", entry.label));
        return;
    }
    const auto location = ghost->GetPosition();
    const auto error = Point(target.position) - location;
    // Placement is forced at the spot (PlacePiece), so the stock verdict doesn't hold a piece back.
    switch (commit->pin.Step(true, Length(error), YawError(ghost->data.angle.z, target.angle.z), seconds)) {
    case PinVerdict::Commit: return PlacePiece(*ghost);
    case PinVerdict::Fail:
        return Finish(false, std::format("{} did not settle on its spot ({:.1f} units off)", entry.label, Length(error)));
    case PinVerdict::Wait: break;
    }
    if (commit->observed && Length(location - commit->lastGhost) > 0.01F) commit->residual += error;
    commit->observed = true;
    commit->lastGhost = location;
    const RE::Workshop::ContextData context(player);
    const auto aim = Point(target.position) + BoundOffset(*ghost) + commit->residual;
    static REL::Relocation<void (*)(const RE::NiPoint3&, const RE::Workshop::ContextData&)> pin{ids::Workshop::UpdatePlacementItemTransl};
    pin(aim, context);
    static REL::Relocation<float*> rotation{ids::Workshop::ItemZRotation};
    *rotation = target.angle.z - context.zAngle;
}
}

std::string Refusal(RE::TESObjectREFR& ref, const Catalog& catalog)
{
    if (ref.GetFormType() == RE::ENUM_FORM_ID::kACHR) return "an actor";
    if (&ref == Workbench()) return "the workbench";
    const auto* base = ref.GetObjectReference();
    if (!base || base->GetFormType() == RE::ENUM_FORM_ID::kBNDS) return "a wire";
    static const auto* stash = fusionframework::api::Find<B21Stash_Api>(kB21StashApi);
    if (FUSIONFRAMEWORK_API_HAS(stash, isStashMember) && stash->isStashMember(&ref)) return "shared storage";
    if (const auto placed = Placed(ref); !placed.empty()) return std::string(placed);
    const auto* entry = EntryFor(ref, catalog);
    if (!entry) return "no recipe";
    if (!Known(*entry)) return "recipe not known";
    if (!Storable(entry->recipe) || !Storable(entry->object)) return "not from a plugin";
    return {};
}

bool Selected(std::uint32_t ref)
{
    return std::ranges::any_of(selection, [&](const auto& handle) { const auto live = handle.get(); return live && live->GetFormID() == ref; });
}

std::size_t SelectionSize() { return Live().size(); }

bool Toggle(std::uint32_t target, const Catalog& catalog, std::string& failure)
{
    const RE::NiPointer<RE::TESObjectREFR> ref(RE::TESForm::GetFormByID<RE::TESObjectREFR>(target));
    if (!ref) { failure = "the object is gone"; return false; }
    if (Selected(target)) {
        std::erase_if(selection, [&](const auto& handle) { const auto live = handle.get(); return !live || live == ref; });
        return true;
    }
    if (failure = Refusal(*ref, catalog); !failure.empty()) return false;
    if (Live().size() >= kMaxBlueprintPieces) { failure = "too many objects"; return false; }
    Add(std::span(&ref, 1));
    return true;
}

bool SelectStructure(std::uint32_t target, const Catalog& catalog, std::string& failure)
{
    const auto candidates = Candidates(catalog);
    const auto start = std::ranges::find_if(candidates, [&](const auto& ref) { return ref->GetFormID() == target; });
    if (start == candidates.end()) { failure = "can't go in a blueprint"; return false; }
    std::vector<Footprint> boxes;
    for (const auto& ref : candidates) boxes.push_back(FootprintOf(*ref));
    std::vector<RE::NiPointer<RE::TESObjectREFR>> found;
    for (const auto i : modify::SelectStructure(boxes, static_cast<std::size_t>(start - candidates.begin()))) found.push_back(candidates[i]);
    Add(found);
    return true;
}

bool Grow(const Catalog& catalog, std::string& failure)
{
    const auto candidates = Candidates(catalog);
    std::vector<Footprint> boxes;
    std::vector<std::size_t> chosen;
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        boxes.push_back(FootprintOf(*candidates[i]));
        if (Selected(candidates[i]->GetFormID())) chosen.push_back(i);
    }
    if (chosen.empty()) { failure = "nothing selected"; return false; }
    std::vector<RE::NiPointer<RE::TESObjectREFR>> found;
    for (const auto i : GrowSelection(boxes, chosen)) found.push_back(candidates[i]);
    Add(found);
    return true;
}

void ClearSelection()
{
    selection.clear();
    highlight.Clear();
}

std::vector<std::pair<std::string, std::uint32_t>> SelectionCosts(const Catalog& catalog)
{
    std::vector<std::vector<std::pair<std::string, std::uint32_t>>> costs;
    for (const auto& ref : Live())
        if (const auto* entry = EntryFor(*ref, catalog)) costs.push_back(RecipeCosts(*entry));
    return SumCosts(costs);
}

BlueprintLibrary Library()
{
    const std::lock_guard lock(mutex);
    return library;
}

bool Save(std::size_t slot, const Catalog& catalog, std::string& failure)
{
    std::vector<CapturedObject> objects;
    for (const auto& ref : Live()) {
        if (!Refusal(*ref, catalog).empty()) continue;
        const auto* entry = EntryFor(*ref, catalog);
        objects.push_back({entry->recipe, entry->object, PlacementOf(*ref), FootprintOf(*ref).min.z});
    }
    const std::lock_guard lock(mutex);
    if (unreadable) { failure = "the saved blueprints could not be read"; return false; }
    std::uint64_t id{};
    if (slot) {
        if (slot > library.blueprints.size()) { failure = "that blueprint is gone"; return false; }
        id = library.blueprints[slot - 1].id;
    }
    const auto captured = CaptureBlueprint(objects, 0, "");
    if (const auto refusal = BlueprintRefusal(captured.pieces.size(), library.blueprints.size(), id != 0); !refusal.empty()) {
        failure = refusal;
        return false;
    }
    const auto stored = StoreBlueprint(library, captured.pieces, id ? std::string{} : NextBlueprintName(library, fusionhud::i18n::Text("$FusionHUD_Blueprint", "Blueprint")), id);
    spdlog::info("workshop: blueprint {} {} with {} pieces", stored, id ? "overwritten" : "saved", captured.pieces.size());
    return stored != 0;
}

bool Rename(std::uint64_t id, const std::string& name)
{
    const std::lock_guard lock(mutex);
    if (unreadable || !RenameBlueprint(library, id, name)) return false;
    spdlog::info("workshop: blueprint {} renamed", id);
    return true;
}

bool Delete(std::uint64_t id)
{
    const std::lock_guard lock(mutex);
    if (unreadable || !DeleteBlueprint(library, id)) return false;
    spdlog::info("workshop: blueprint {} deleted", id);
    return true;
}

std::vector<const CatalogEntry*> Resolve(const Blueprint& blueprint, const Catalog& catalog)
{
    std::vector<const CatalogEntry*> result;
    for (const auto& piece : blueprint.pieces) {
        const auto positions = Positions(catalog.byObject, piece.object);
        const auto found = std::ranges::find_if(positions, [&](auto at) {
            const auto& entry = catalog.entries[at];
            return entry.recipe == piece.recipe && entry.placementSupported && Known(entry);
        });
        result.push_back(found != positions.end() ? &catalog.entries[*found] : nullptr);
    }
    return result;
}

void Preview(std::uint64_t id, const Catalog& catalog)
{
    if (id == previewID) return;
    DestroyProxies();
    previewID = id;
    if (const auto blueprint = Previewed()) {
        const auto entries = Resolve(*blueprint, catalog);
        if (entries.front() && !commit) SelectRecipe(*entries.front());
    }
}

std::string Blocker(const Catalog& catalog)
{
    const auto blueprint = Previewed();
    if (!blueprint) return "nothing selected";
    if (commit) return "placing";
    const auto entries = Resolve(*blueprint, catalog);
    if (const auto missing = std::ranges::count(entries, nullptr)) return std::format("{} pieces are unavailable", missing);
    if (!PivotGhost(*blueprint)) return "no placement preview for the blueprint";
    if (!PlacementValid()) return "the first piece can't be placed here";
    std::vector<std::pair<const CatalogEntry*, std::uint32_t>> needed;
    for (const auto* entry : entries) {
        const auto found = std::ranges::find(needed, entry, &std::pair<const CatalogEntry*, std::uint32_t>::first);
        if (found == needed.end()) needed.emplace_back(entry, 1);
        else ++found->second;
    }
    for (const auto& [entry, count] : needed)
        if (AvailableCount(*entry) < count) return std::format("not enough materials for {} {}", count, entry->label);
    if (!Affordable(entries)) return "not enough materials";
    if (!(engine::Budget() < 1)) return "the workshop budget is full";
    if (targets.size() != blueprint->pieces.size()) return "placing the preview";
    if (const auto outside = OutsideArea(targets); !outside.empty()) return std::string(outside);
    return {};
}

bool Place(const Catalog& catalog, std::string& failure)
{
    const auto blueprint = Previewed();
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (failure = Blocker(catalog); !failure.empty()) return false;
    const auto ghost = PivotGhost(*blueprint);
    if (!player || !ghost) { failure = "no placement preview"; return false; }
    Commit started;
    for (const auto* entry : Resolve(*blueprint, catalog)) started.entries.push_back(*entry);
    started.targets = targets;
    DestroyProxies();
    const auto id = ghost->GetFormID();
    // Every piece, and the rollback of a failed placement, is one undo.
    fusionframework::workshop::journal::BeginAction();
    if (!RE::Workshop::PlaceCurrentReference(RE::Workshop::ContextData(player))) {
        fusionframework::workshop::journal::EndAction();
        failure = "the workshop refused the first piece";
        return false;
    }
    if (auto* placed = RE::TESForm::GetFormByID<RE::TESObjectREFR>(id)) started.placed.push_back(placed->GetHandle());
    commit = std::move(started);
    spdlog::info("workshop: placing blueprint {} ({} pieces)", blueprint->name, commit->entries.size());
    return true;
}

bool PlaceAt(std::vector<CatalogEntry> entries, std::vector<Placement> at, PlaceDone done, std::optional<CatalogEntry> after, std::string& failure)
{
    std::vector<const CatalogEntry*> pieces;
    for (const auto& entry : entries) pieces.push_back(&entry);
    if (commit) failure = "placing";
    else if (entries.empty() || entries.size() != at.size()) failure = "nothing to place";
    else if (!Affordable(pieces)) failure = "not enough materials";
    else if (!(engine::Budget() < 1)) failure = "the workshop budget is full";
    else failure = OutsideArea(at);
    if (!failure.empty()) return false;
    DestroyProxies();
    previewID = 0;
    Commit started;
    started.entries = std::move(entries);
    started.targets = std::move(at);
    started.next = 0;
    started.done = std::move(done);
    started.wasModify = engine::ModifyMode();
    started.after = std::move(after);
    if (started.wasModify) engine::SetModifyMode(false, false);
    commit = std::move(started);
    spdlog::info("workshop: placing {} pieces at their spots", commit->entries.size());
    return true;
}

bool Placing() { return commit.has_value(); }

void HighlightRefs(std::vector<std::uint32_t> refs) { highlighted = std::move(refs); }

void Tick(float seconds, bool groupSelect, std::uint32_t cursor)
{
    if (commit) {
        highlight.Clear();
        return Advance(seconds);
    }
    std::vector<RE::NiAVObject*> shown;
    RE::NiAVObject* picked{};
    if (groupSelect) {
        DestroyProxies();
        if (auto* ref = cursor ? RE::TESForm::GetFormByID<RE::TESObjectREFR>(cursor) : nullptr) picked = ref->Get3D();
        const auto live = Live();
        for (const auto& ref : live) shown.push_back(ref->Get3D());
        if (!live.empty() && picked && !Selected(cursor)) shown.push_back(picked);
    } else if (const auto blueprint = Previewed()) {
        if (const auto ghost = PivotGhost(*blueprint)) {
            ShowProxies(*blueprint, *ghost);
            shown.push_back(ghost->Get3D());
            for (const auto& proxy : proxies)
                if (const auto ref = proxy.ref.get()) shown.push_back(ref->Get3D());
        } else DestroyProxies();
    } else {
        DestroyProxies();
        for (const auto id : highlighted)
            if (auto* ref = RE::TESForm::GetFormByID<RE::TESObjectREFR>(id); ref && !ref->IsDisabled()) shown.push_back(ref->Get3D());
    }
    highlight.Show(std::move(shown), picked);
}

void Stop(std::string_view reason)
{
    if (commit) Finish(false, reason);
    DestroyProxies();
    previewID = 0;
    ClearSelection();
}

void BeforeSave()
{
    // Preview pieces are created references and the highlight is live render state; neither belongs in a save.
    DestroyProxies();
    highlight.Clear();
}

bool PinnedEye(RE::NiPoint3& origin, RE::NiPoint3& direction)
{
    const std::lock_guard lock(eyeMutex);
    if (!eye) return false;
    origin = eye->first;
    direction = eye->second;
    return true;
}

void Save(const F4SE::SerializationInterface* serial)
{
    const std::lock_guard lock(mutex);
    if (unreadable) {
        if (serial->OpenRecord(kSaveTag, unreadable->first))
            serial->WriteRecordData(unreadable->second.data(), static_cast<std::uint32_t>(unreadable->second.size()));
        return;
    }
    if (library.blueprints.empty() && library.nextID == 1) return;
    const auto bytes = EncodeBlueprints(library).dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    if (!serial->OpenRecord(kSaveTag, kRecordVersion) || !serial->WriteRecordData(bytes.data(), static_cast<std::uint32_t>(bytes.size())))
        spdlog::error("workshop: failed to save blueprints");
}

bool LoadRecord(const F4SE::SerializationInterface* serial, unsigned type, unsigned version, unsigned length)
{
    if (type != kSaveTag) return false;
    if (length > kMaxRecordBytes) {
        spdlog::error("workshop: blueprint record ({} bytes) damaged; dropped", length);
        return true;
    }
    std::string bytes(length, '\0');
    const auto read = serial->ReadRecordData(bytes.data(), length);
    const std::lock_guard lock(mutex);
    const auto decoded = version == kRecordVersion && read == length ? DecodeBlueprints(nlohmann::json::parse(bytes, nullptr, false)) : std::nullopt;
    if (decoded) library = *decoded;
    else {
        spdlog::error("workshop: blueprint record (version {}, {} bytes) unreadable; kept unchanged", version, length);
        unreadable = std::pair{version, std::move(bytes)};
    }
    return true;
}

void Revert()
{
    const std::lock_guard lock(mutex);
    library = {};
    unreadable.reset();
}
}
