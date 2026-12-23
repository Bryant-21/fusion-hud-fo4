#include "pch.h"
#include "workshop/Icons.h"
#include "workshop/Modify.h"
#include "workshop/BuildCamera.h"
#include "workshop/ModifyBlueprint.h"
#include "workshop/ModifyLock.h"
#include "workshop/ModifyReplace.h"
#include "workshop/Pieces.h"
#include "workshop/Workshop.h"
#include "workshop/WorkshopPull.h"
#include "workshop/core/HistoryRules.h"
#include "workshop/core/WorkshopRules.h"
#include "GameIDs.h"
#include "hud/Keybinds.h"
#include "hud/Providers.h"
#include "hud/Settings.h"
#include "hud/UiText.h"
#include "lists/Typing.h"
#include "fusionframework/Translations.h"
#include "fusionframework/WorkshopJournal.h"
#include "fusionframework/WorkshopLayers.h"
#include "fusionframework/WorkshopSession.h"
#include "fusionhud/Provider.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Keybindings.h"
#include "fusionui/PadText.h"

#include <RE/C/ControlMap.h>
#include <RE/W/Workshop.h>
#include <charconv>
#include <chrono>
#include <mutex>
#include <nlohmann/json.hpp>

// Every callback runs on the UI thread.
namespace fusionhud::workshop::modify {
namespace {
namespace provided = pull::workshop;
namespace journal = fusionframework::workshop::journal;
namespace layers = fusionframework::workshop::layers;
using Clock = std::chrono::steady_clock;

constexpr std::uint32_t kUndoSteps = 200;

constexpr std::uint32_t kHistoryRecord = 'WRCT', kHistoryVersion = 1;

// RECENT history; saved and loaded on the main thread.
std::mutex historyMutex;
BuildHistory history;
std::optional<std::pair<std::uint32_t, std::string>> unreadableHistory;

bool open{};
Catalog catalog;
std::uint64_t catalogGeneration{};
BlueprintLibrary blueprints;
std::uint64_t blueprintChoice{};
bool blueprintSaving{}, grouping{};
std::size_t overwriteArmed{};
std::uint32_t groupCursor{};
std::uint32_t replaceTarget{}, replaceChoice{UINT32_MAX};
std::vector<std::uint32_t> replaceCandidates;
std::uint32_t lockTarget{}, lockViewed{};
std::size_t lockChoice{};
std::string message;
Clock::time_point messageUntil{};

// Clone: the held object is dropped first, then the copy's ghost is selected and turned like the original.
struct CloneStep {
    CatalogEntry entry;
    float yaw{};
    Clock::time_point until;
    bool selected{};
};
std::optional<CloneStep> cloning;

// LAYERS: the chosen tile, kNewLayer for New Layer.
constexpr std::uint32_t kNewLayer = UINT32_MAX;
std::uint32_t layerChoice{};

// A layer or blueprint name being typed; the typing callback writes it on the input thread.
struct Naming {
    std::string typed, prompt;
};
std::mutex nameMutex;
std::optional<Naming> naming;

std::uint64_t deleteArmed{};
Clock::time_point deleteArmedUntil{};

bool LayersOn() { return settings::Effective()->GetBool("Workshop", "bLayers", false); }

std::vector<layers::Info> Layers()
{
    std::array<layers::Info, layers::kMaxLayers + 1> found{};
    const auto count = std::min<std::size_t>(layers::List(found.data(), static_cast<std::uint32_t>(found.size())), found.size());
    return {found.begin(), found.begin() + static_cast<std::ptrdiff_t>(count)};
}

std::optional<layers::Info> ChosenLayer()
{
    for (const auto& info : Layers())
        if (info.id == layerChoice) return info;
    return std::nullopt;
}

std::string LayerLabel(const layers::Info& info)
{
    return info.id == layers::kDefault ? fusionhud::i18n::Text("$FusionHUD_LayerDefault", "Default") : std::string(info.name);
}

std::vector<std::uint32_t> LayerMembers(std::uint32_t layer)
{
    std::vector<std::uint32_t> refs(layers::Members(layer, nullptr, 0));
    refs.resize(layers::Members(layer, refs.data(), static_cast<std::uint32_t>(refs.size())));
    return refs;
}

// `rename` runs on the main thread with the finished text.
void StartNaming(const std::string& initial, std::string prompt, bool pad, std::function<bool(const std::string&)> rename)
{
    if (lists::typing::Active(lists::typing::Target::Workshop)) return;
    {
        const std::lock_guard lock(nameMutex);
        naming = Naming{initial, std::move(prompt)};
    }
    if (pad) lists::typing::ExpectPad(lists::typing::Target::Workshop);
    lists::typing::Start(lists::typing::Target::Workshop, initial, [rename = std::move(rename)](const std::string& text, bool done) {
        {
            const std::lock_guard lock(nameMutex);
            if (done) naming.reset();
            else if (naming) naming->typed = text;
        }
        if (done && !text.empty())
            F4SE::GetTaskInterface()->AddTask([rename, text] {
                if (rename(text)) RE::UIUtils::PlayMenuSound("UIMenuOK");
            });
    });
}

void RenameLayer(bool pad)
{
    const auto chosen = ChosenLayer();
    if (!chosen || chosen->id == layers::kDefault) return;
    StartNaming(chosen->name, fusionhud::i18n::Text("$FusionHUD_LayerNamePrompt", "Layer name: {}"), pad,
        [id = chosen->id](const std::string& text) { return layers::Rename(id, text.c_str()); });
}

std::string Text(std::string_view key, std::string_view english)
{
    auto text = fusionframework::translations::Translate(key);
    return text.empty() || text == key ? std::string(english) : text;
}

void Notify(std::string text)
{
    message = std::move(text);
    messageUntil = Clock::now() + std::chrono::seconds(4);
}

std::string_view Open(const FUSIONHUD_WorkshopState& state) { return state.category ? state.category : ""; }

RE::TESObjectREFR* RefByID(std::uint32_t id) { return id ? RE::TESForm::GetFormByID<RE::TESObjectREFR>(id) : nullptr; }

RE::TESObjectREFR* InView(const FUSIONHUD_WorkshopState& state)
{
    return static_cast<RE::TESObjectREFR*>(const_cast<void*>(state.target));
}

std::optional<std::uint64_t> Number(const char* id)
{
    std::uint64_t value{};
    const std::string_view text = id ? id : "";
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc{} && end == text.data() + text.size() && !text.empty() ? std::optional(value) : std::nullopt;
}

struct Thumb { std::string texture, file; };
Thumb ThumbOf(const void* node, const RE::BGSConstructibleObject* recipe, const RE::TESForm* object)
{
    if (!recipe) return {};
    auto extra = provided::RecipeOf(node, recipe, object ? object : recipe->GetCreatedItem());
    if (extra.thumbnail.empty() && extra.thumbnailFile.empty()) extra.thumbnailFile = icons::Thumbnail(recipe, object);
    return {std::move(extra.thumbnail), std::move(extra.thumbnailFile)};
}
Thumb ThumbOf(const CatalogEntry& entry)
{
    // Tree paths ascend (depth-first read).
    const auto found = std::ranges::lower_bound(catalog.tree.recipes, entry.path, {}, &engine::Entry::path);
    if (found != catalog.tree.recipes.end() && found->path == entry.path) return ThumbOf(found->node, found->recipe, found->object);
    return ThumbOf(nullptr, FormOf<RE::BGSConstructibleObject>(entry.recipe), FormOf(entry.object));
}

std::string GameSetting(std::string_view name)
{
    auto* settings = RE::GameSettingCollection::GetSingleton();
    const auto* setting = settings ? settings->GetSetting(name) : nullptr;
    return setting && setting->GetType() == RE::Setting::SETTING_TYPE::kString ? std::string(setting->GetString()) : std::string{};
}

std::string KeyName(std::uint32_t vk) { return vk ? fusionui::keys::KeyName(fusionui::keys::FromVirtualKey(vk)) : "?"; }

std::uint32_t HotkeyVk(const char* id) { return static_cast<std::uint32_t>(keybinds::Key(id).first); }

std::array<std::string, 2> CameraHelp(bool gamepad)
{
    if (gamepad) {
        using fusionui::padtext::Token;
        const auto bound = [](const char* id, std::string_view text) { return Token(keybinds::Pad(id), text); };
        const auto move = Token(FUSIONUI_PAD_LS, "LS"), look = Token(FUSIONUI_PAD_RS, "RS"), up = bound("buildCameraRiseKey", "D-pad Up"),
                   down = bound("buildCameraFallKey", "Down"), speed = bound("buildCameraFastKey", "D-pad Right");
        return {std::vformat(fusionhud::i18n::Text("$FusionHUD_CameraMoveLook", "MOVE: {}   LOOK: {}"), std::make_format_args(move, look)),
            std::vformat(fusionhud::i18n::Text("$FusionHUD_CameraRiseFallSpeed", "RISE / FALL: {} / {}   SPEED: {}"), std::make_format_args(up, down, speed))};
    }
    const auto* map = RE::ControlMap::GetSingleton();
    const auto key = [&](std::string_view event) {
        const auto code = map ? map->GetMappedKey(event, RE::INPUT_DEVICE::kKeyboard) : RE::ControlMap::kInvalid;
        return KeyName(code == RE::ControlMap::kInvalid ? 0 : code);
    };
    const auto forward = key("Forward"), back = key("Back"), left = key("StrafeLeft"), right = key("StrafeRight"), sprint = key("Sprint");
    const auto rise = KeyName(HotkeyVk("buildCameraRiseKey")), fall = KeyName(HotkeyVk("buildCameraFallKey"));
    return {std::vformat(fusionhud::i18n::Text("$FusionHUD_CameraMoveKeys", "MOVE: {} / {} / {} / {}"), std::make_format_args(forward, back, left, right)),
        std::vformat(fusionhud::i18n::Text("$FusionHUD_CameraRiseFallSpeed", "RISE / FALL: {} / {}   SPEED: {}"), std::make_format_args(rise, fall, sprint))};
}

// Reads the workshop and moves the per-category state; the first callback of each refresh.
void Refresh(const FUSIONHUD_WorkshopState& state)
{
    if (catalog.entries.empty() || catalogGeneration != engine::TreeGeneration()) {
        catalogGeneration = engine::TreeGeneration();
        catalog = ReadCatalog();
    }
    if (auto saved = blueprint::Library(); saved != blueprints) blueprints = std::move(saved);
    const auto category = state.modify ? Open(state) : std::string_view{};
    if (const auto placed = replace::TakeReplaced()) replaceTarget = placed;
    if (category != "replace") replaceTarget = 0;
    if (category != "lock") lockTarget = lockViewed = 0;
    grouping = category == "blueprint";
    if (!grouping) {
        blueprintSaving = false;
        if (blueprint::SelectionSize()) blueprint::ClearSelection();
    }
    auto* view = state.holding ? nullptr : InView(state);
    groupCursor = grouping && view ? view->GetFormID() : 0;
    if (category == "lock" && view && view->GetFormID() != lockViewed) {
        lockViewed = view->GetFormID();
        lockTarget = lock::Refusal(*view).empty() ? lockViewed : 0;
        if (lockTarget) lockChoice = InitialLockOption(lock::Level(*view));
    }
    auto* replaced = replaceTarget ? RefByID(replaceTarget) : view;
    std::vector<std::uint32_t> candidates;
    if (replaced && replaced->GetObjectReference() && replace::Refusal(*replaced).empty())
        candidates = Replacements(catalog, Identity(replaced->GetObjectReference()));
    if (category == "replace" && !replaceTarget && !candidates.empty()) replaceTarget = replaced->GetFormID();
    if (candidates != replaceCandidates || replaceChoice >= catalog.entries.size()) {
        replaceCandidates = std::move(candidates);
        if (std::ranges::find(replaceCandidates, replaceChoice) == replaceCandidates.end())
            replaceChoice = replaceCandidates.empty() ? UINT32_MAX : replaceCandidates.front();
    }
    if (!FindBlueprint(blueprints, blueprintChoice)) blueprintChoice = blueprints.blueprints.empty() ? 0 : blueprints.blueprints.front().id;
    if (category == "layers") {
        if (layerChoice != kNewLayer && !ChosenLayer()) layerChoice = layers::Active();
        blueprint::HighlightRefs(layerChoice == kNewLayer ? std::vector<std::uint32_t>{} : LayerMembers(layerChoice));
    } else {
        blueprint::HighlightRefs({});
        lists::typing::Stop(lists::typing::Target::Workshop);
    }
}

bool CanLock(const FUSIONHUD_WorkshopState& state)
{
    auto* ref = lockTarget ? RefByID(lockTarget) : state.holding ? nullptr : InView(state);
    return ref && lock::Refusal(*ref).empty();
}

void AddCategory(FUSIONHUD_WorkshopCategorySink& sink, const char* id, const std::string& label, const char* icon, bool modify, bool enabled = true)
{
    const FUSIONHUD_WorkshopProviderCategory category{sizeof(category), id, label.c_str(), icon, modify, !modify, enabled};
    sink.add(sink.host, &category);
}

struct TileText { std::string id, label, action; Thumb thumb; };
void AddTile(FUSIONHUD_WorkshopTileSink& sink, const TileText& text, std::int32_t state, const void* recipe = nullptr,
    const void* preview = nullptr, bool selected = false)
{
    const FUSIONHUD_WorkshopTile tile{sizeof(tile), text.id.c_str(), text.label.c_str(),
        text.thumb.texture.empty() ? nullptr : text.thumb.texture.c_str(), text.thumb.file.empty() ? nullptr : text.thumb.file.c_str(),
        state, recipe, preview, text.action.empty() ? nullptr : text.action.c_str(), selected};
    sink.add(sink.host, &tile);
}

void AddRow(FUSIONHUD_WorkshopRowSink& sink, std::int32_t section, const std::string& label, const std::string& value, const char* icon = nullptr)
{
    const FUSIONHUD_WorkshopRow row{sizeof(row), section, icon, label.c_str(), value.c_str(), 0};
    sink.add(sink.host, &row);
}

// Stock reads what the workshop holds only for the selected Build recipe, so each row shows the amount alone.
void AddCosts(FUSIONHUD_WorkshopCard* out, FUSIONHUD_WorkshopRowSink& rows, const std::vector<std::pair<std::string, std::uint32_t>>& costs)
{
    fusionhud::Claim(out, FUSIONHUD_WORKSHOP_CARD_REQUIREMENTS, &FUSIONHUD_WorkshopCard::requirements, 1);
    for (const auto& [name, amount] : costs) AddRow(rows, 0, name, std::to_string(amount));
}

void Refused(const std::string& failure)
{
    Notify(failure == "no recipe" || failure == "recipe not known" ?
        fusionhud::i18n::Text("$FusionHUD_BlueprintMissingRequirements", "Cannot add to Blueprint: Missing requirements") :
        failure == "too many objects" ? fusionhud::i18n::Text("$FusionHUD_BlueprintTooBig", "Requested blueprint contains too many objects.") :
        fusionhud::i18n::Text("$FusionHUD_BlueprintInvalidItem", "Blueprint contains invalid item."));
    RE::UIUtils::PlayMenuSound("UIWorkshopModeItemPutDownFail");
    spdlog::info("workshop: blueprint refused: {}", failure);
}

// The recipe the player would build `object` with.
const CatalogEntry* EntryForObject(const RE::TESForm* object)
{
    const auto positions = object ? Positions(catalog.byObject, Identity(object)) : std::span<const std::uint32_t>{};
    const auto found = std::ranges::find_if(positions, [](auto index) {
        const auto& entry = catalog.entries[index];
        return entry.placementSupported && !entry.recipe.plugin.empty() && Known(entry);
    });
    return found != positions.end() ? &catalog.entries[*found] : nullptr;
}

std::optional<CatalogEntry> HeldGhost()
{
    if (engine::ModifyMode()) return std::nullopt;
    const auto* data = RE::Workshop::GetCurrentPlacementItemData();
    const auto ghost = data && data->isSet ? data->placementItem.get() : nullptr;
    const auto* entry = ghost ? EntryForObject(ghost->GetObjectReference()) : nullptr;
    return entry ? std::optional(*entry) : std::nullopt;
}

// The journal's placer: what an undo or redo brings back is built again through the blueprint placement, at its cost.
void PlacePieces(const journal::Piece* pieces, std::uint32_t count, journal::PlaceDone done)
{
    std::vector<CatalogEntry> entries;
    std::vector<Placement> at;
    std::vector<std::size_t> buildable;
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto* entry = EntryForObject(RE::TESForm::GetFormByID(pieces[i].object));
        if (!entry) continue;
        const auto& [position, angle] = pieces[i].at;
        entries.push_back(*entry);
        at.push_back({{position[0], position[1], position[2]}, {angle[0], angle[1], angle[2]}});
        buildable.push_back(i);
    }
    const auto report = [done, count, buildable](bool ok, std::vector<std::uint32_t> placed, std::string reason) {
        std::vector<std::uint32_t> refs(count);
        for (std::size_t i = 0; ok && i < placed.size() && i < buildable.size(); ++i) refs[buildable[i]] = placed[i];
        done(ok, refs.data(), count, reason.c_str());
    };
    if (entries.empty()) return report(true, {}, {});
    std::string failure;
    if (!blueprint::PlaceAt(std::move(entries), std::move(at), report, HeldGhost(), failure)) done(false, nullptr, 0, failure.c_str());
}

void Undone(bool undo, const journal::Report& report)
{
    if (!report.ok) {
        RE::UIUtils::PlayMenuSound("UIWorkshopModeItemPutDownFail");
        Notify(undo ? fusionhud::i18n::Text("$FusionHUD_UndoRefused", "Can't undo that: not enough materials, budget or room.") :
                      fusionhud::i18n::Text("$FusionHUD_RedoRefused", "Can't redo that: not enough materials, budget or room."));
        return;
    }
    auto text = undo ? fusionhud::i18n::Text("$FusionHUD_Undone", "Undone") : fusionhud::i18n::Text("$FusionHUD_Redone", "Redone");
    if (const auto gone = report.missing)
        text += std::vformat(fusionhud::i18n::Text("$FusionHUD_UndoGone", " ({} already gone)"), std::make_format_args(gone));
    if (const auto wires = report.lostWires)
        text += std::vformat(fusionhud::i18n::Text("$FusionHUD_UndoWiresLost", ". {} wires can't be restored; connect them again."), std::make_format_args(wires));
    Notify(std::move(text));
}

void Journal(bool undo)
{
    const auto status = undo ? journal::Undo([](const journal::Report& report) { Undone(true, report); }) :
                               journal::Redo([](const journal::Report& report) { Undone(false, report); });
    if (status == journal::Status::Nothing)
        Notify(undo ? fusionhud::i18n::Text("$FusionHUD_NothingToUndo", "Nothing to undo") : fusionhud::i18n::Text("$FusionHUD_NothingToRedo", "Nothing to redo"));
    else if (status == journal::Status::Unavailable) RE::UIUtils::PlayMenuSound("UIWorkshopModeItemPutDownFail");
}

const CatalogEntry* CloneSource(const FUSIONHUD_WorkshopState& state)
{
    auto* ref = state.modify ? InView(state) : nullptr;
    const auto* base = ref ? ref->GetObjectReference() : nullptr;
    return base && base->GetFormType() != RE::ENUM_FORM_ID::kBNDS ? EntryForObject(base) : nullptr;
}

void Clone(const FUSIONHUD_WorkshopState& state)
{
    const auto* entry = CloneSource(state);
    auto* ref = InView(state);
    if (!entry || !ref) return Notify(fusionhud::i18n::Text("$FusionHUD_CloneNoRecipe", "There is no recipe to copy this with."));
    if (!AvailableCount(*entry)) {
        RE::UIUtils::PlayMenuSound("UIWorkshopModeItemPutDownFail");
        return Notify(fusionhud::i18n::Text("$FusionHUD_CloneNoMaterials", "Not enough materials to copy this."));
    }
    if (state.holding) {
        auto* workshop = Workbench();
        if (!engine::PerformEdit(Act::ModifyAccept, engine::ReadEditTarget(workshop), workshop)) return;
    }
    cloning = CloneStep{*entry, ref->data.angle.z, Clock::now() + std::chrono::seconds(2)};
}

// Main thread, each frame: waits for the drop and the switch to Build, then turns the new ghost once.
void AdvanceClone()
{
    if (!cloning) return;
    if (Clock::now() > cloning->until) {
        spdlog::info("workshop: clone of {} gave up waiting for the workshop", cloning->entry.label);
        cloning.reset();
        return;
    }
    if (!cloning->selected) {
        if (engine::EditingObject()) return;
        if (engine::ModifyMode()) {
            engine::SetModifyMode(false, false);
            return;
        }
        cloning->selected = SelectRecipe(cloning->entry);
        return;
    }
    const auto* data = RE::Workshop::GetCurrentPlacementItemData();
    const auto ghost = data && data->isSet ? data->placementItem.get() : nullptr;
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!ghost || !player || engine::ModifyMode() || ghost->GetObjectReference() != FormOf(cloning->entry.object)) return;
    // The held object's yaw is kept relative to the player's facing.
    static REL::Relocation<float*> rotation{ids::Workshop::ItemZRotation};
    *rotation = cloning->yaw - player->data.angle.z;
    RE::UIUtils::PlayMenuSound("UIWorkshopModeItemPickUpGeneric");
    cloning.reset();
}

// The workshop-mode conveniences the player turned on, each off by default; none with our menu off.
std::uint32_t SessionEffects()
{
    namespace session = fusionframework::workshop::session;
    const auto config = settings::Effective();
    std::uint32_t effects{};
    if (!config->GetBool("Workshop", "bEnabled", true)) return effects;
    for (const auto& [key, effect] : std::array<std::pair<const char*, std::uint32_t>, 6>{{{"bInvisible", session::kInvisible},
             {"bNoFallDamage", session::kNoFallDamage}, {"bUnlimitedCarry", session::kUnlimitedCarry}, {"bClearWeather", session::kClearWeather},
             {"bFreezeTime", session::kFreezeTime}, {"bFreeBuild", session::kFreeBuild}}})
        if (config->GetBool("Workshop", key, false)) effects |= effect;
    return effects;
}

void Begin()
{
    open = true;
    RecordUndo();
    fusionframework::workshop::session::Set(SessionEffects());
    catalog = {};
    Forget();
    replaceTarget = lockTarget = lockViewed = groupCursor = 0;
    replaceChoice = UINT32_MAX;
    replaceCandidates.clear();
    lockChoice = overwriteArmed = 0;
    blueprintChoice = 0;
    blueprintSaving = grouping = false;
    cloning.reset();
    layerChoice = layers::kDefault;
    message.clear();
}

void End()
{
    open = false;
    replace::Abort("the menu closed");
    blueprint::Stop("the menu closed");
    blueprint::HighlightRefs({});
    lists::typing::Stop(lists::typing::Target::Workshop);
    camera::UseCameraControls();
    catalog = {};
    Forget();
}

bool Act(std::string_view category, std::int32_t action, const char* id)
{
    if (replace::Active() || blueprint::Placing()) return true;
    const auto number = Number(id);
    std::string failure;
    if (category == "blueprints") {
        if (!number || !FindBlueprint(blueprints, *number)) return false;
        if (action == FUSIONHUD_WORKSHOP_SELECT) blueprintChoice = *number;
        else if (*number == blueprintChoice && !blueprint::Place(catalog, failure)) {
            RE::UIUtils::PlayMenuSound("UIWorkshopModeItemPutDownFail");
            Notify(fusionhud::i18n::Text("$FusionHUD_BlueprintCantPlaceHere", "You can't place that blueprint at this location."));
        }
    } else if (category == "layers") {
        const std::string_view tile = id ? id : "";
        if (tile == "new") {
            layerChoice = kNewLayer;
            if (action != FUSIONHUD_WORKSHOP_ACTIVATE) return true;
            const auto created = layers::Create(nullptr);
            if (!created) return Notify(fusionhud::i18n::Text("$FusionHUD_LayersFull", "No more layers: 15 is the most.")), true;
            layerChoice = created;
        } else {
            if (!number) return false;
            layerChoice = static_cast<std::uint32_t>(*number);
            if (action != FUSIONHUD_WORKSHOP_ACTIVATE || !layers::Activate(layerChoice)) return true;
        }
        RE::UIUtils::PlayMenuSound("UIMenuOK");
        if (const auto chosen = ChosenLayer()) {
            const auto name = LayerLabel(*chosen);
            Notify(std::vformat(fusionhud::i18n::Text("$FusionHUD_LayerNowActive", "Active layer: {}"), std::make_format_args(name)));
        }
    } else if (category == "lock") {
        if (!number || *number >= kLockLevels.size() || !lockTarget) return false;
        lockChoice = static_cast<std::size_t>(*number);
        if (action == FUSIONHUD_WORKSHOP_ACTIVATE && !lock::Apply(lockTarget, lockChoice, failure)) spdlog::info("workshop: lock refused: {}", failure);
    } else if (category == "replace") {
        if (!number || std::ranges::find(replaceCandidates, *number) == replaceCandidates.end()) return false;
        replaceChoice = static_cast<std::uint32_t>(*number);
        if (action == FUSIONHUD_WORKSHOP_ACTIVATE && !replace::Begin(replaceTarget, catalog.entries[replaceChoice], failure))
            spdlog::info("workshop: replace refused: {}", failure);
    } else return false;
    return true;
}

bool Hint(const FUSIONHUD_WorkshopState& state, std::string_view hint)
{
    std::string failure;
    if (hint == "camera" || hint == "controls") return true;  // the build camera's own input reads these keys
    if (hint == "delete") {
        const auto* saved = FindBlueprint(blueprints, blueprintChoice);
        if (!saved) return true;
        if (deleteArmed != saved->id || Clock::now() > deleteArmedUntil) {
            deleteArmed = saved->id;
            deleteArmedUntil = Clock::now() + std::chrono::seconds(4);
            const auto& name = saved->name;
            Notify(std::vformat(fusionhud::i18n::Text("$FusionHUD_BlueprintDeleteConfirm", "Delete {}? Press again to delete it."), std::make_format_args(name)));
            return true;
        }
        deleteArmed = 0;
        message.clear();
        return blueprint::Delete(blueprintChoice), true;
    }
    if (hint == "bpname") {
        if (const auto* saved = FindBlueprint(blueprints, blueprintChoice))
            StartNaming(saved->name, fusionhud::i18n::Text("$FusionHUD_BlueprintNamePrompt", "Blueprint name: {}"), state.gamepad,
                [id = saved->id](const std::string& text) { return blueprint::Rename(id, text); });
        return true;
    }
    if (hint == "layerhide" || hint == "layername") {
        if (const auto chosen = ChosenLayer()) {
            if (hint == "layername") RenameLayer(state.gamepad);
            else layers::SetHidden(chosen->id, !chosen->hidden);
        }
        return true;
    }
    if (hint == "clone") {
        if (!replace::Active() && !blueprint::Placing() && !cloning) Clone(state);
        return true;
    }
    if (hint == "undo" || hint == "redo") {
        if (!replace::Active() && !blueprint::Placing()) Journal(hint == "undo");
        return true;
    }
    if (!grouping || replace::Active() || blueprint::Placing()) return false;
    if (hint == "create") {
        if (blueprint::SelectionSize()) blueprintSaving = true, overwriteArmed = 0;
        return true;
    }
    if (hint == "clear") return blueprint::ClearSelection(), true;
    const bool done = hint == "grow" ? blueprint::Grow(catalog, failure) :
        !groupCursor ? (failure = "nothing in view", false) :
        hint == "toggle" ? blueprint::Toggle(groupCursor, catalog, failure) :
        hint == "structure" ? blueprint::SelectStructure(groupCursor, catalog, failure) : (failure = "unknown hint", false);
    if (!done) Refused(failure);
    return true;
}

void SaveBlueprint(std::uint32_t row)
{
    if (!blueprintSaving || row > blueprints.blueprints.size()) return;
    if (row && overwriteArmed != row) {
        overwriteArmed = row;
        Notify(fusionhud::i18n::Text("$FusionHUD_BlueprintOverwrite", "Overwrite selected blueprint?"));
        return;
    }
    overwriteArmed = 0;
    if (std::string failure; !blueprint::Save(row, catalog, failure)) return Refused(failure);
    RE::UIUtils::PlayMenuSound("UIMenuOK");
    blueprintSaving = false;
    blueprint::ClearSelection();
}

void Categories(void*, const FUSIONHUD_WorkshopState* state, FUSIONHUD_WorkshopCategorySink* sink)
{
    Refresh(*state);
    if (!state->modify) {
        bool recent{};
        {
            const std::lock_guard lock(historyMutex);
            recent = !history.recent.entries.empty();
        }
        if (recent) AddCategory(*sink, "recent", fusionhud::i18n::Text("$FusionHUD_RecentCaps", "RECENT"), "camp.category.history", false);
        if (!blueprints.blueprints.empty()) AddCategory(*sink, "blueprints", fusionhud::i18n::Text("$FusionHUD_BlueprintsCaps", "BLUEPRINTS"), "camp.category.blueprint", false);
        return;
    }
    AddCategory(*sink, "lock", fusionhud::i18n::Text("$FusionHUD_LockCaps", "LOCK"), "camp.category.lock", true, CanLock(*state));
    AddCategory(*sink, "blueprint", fusionhud::i18n::Text("$FusionHUD_BlueprintCaps", "BLUEPRINT"), "camp.category.blueprint", true);
    AddCategory(*sink, "replace", fusionhud::i18n::Text("$FusionHUD_ReplaceCaps", "REPLACE"), "camp.category.replace", true, !replaceCandidates.empty() || replace::Active());
    if (LayersOn()) AddCategory(*sink, "layers", fusionhud::i18n::Text("$FusionHUD_LayersCaps", "LAYERS"), "camp.category.floors", true);
}

void Tiles(void*, const FUSIONHUD_WorkshopState*, const char* category, FUSIONHUD_WorkshopTileSink* sink)
{
    const std::string_view id = category ? category : "";
    if (id == "recent") {
        std::vector<CatalogEntry> recent;
        {
            const std::lock_guard lock(historyMutex);
            recent = history.recent.Resolve(catalog.entries, catalog.byObject);
        }
        for (std::size_t i = 0; i < recent.size(); ++i) {
            const auto& entry = recent[i];
            AddTile(*sink, {std::to_string(i), entry.label, {}, ThumbOf(entry)}, FUSIONHUD_WORKSHOP_TILE_BUILDABLE,
                FormOf<RE::BGSConstructibleObject>(entry.recipe));
        }
    } else if (id == "blueprints") {
        const auto blocked = !blueprint::Blocker(catalog).empty();
        for (const auto& saved : blueprints.blueprints)
            AddTile(*sink, {std::to_string(saved.id), saved.name, Text("$BUILD", "Build"), {}},
                saved.id == blueprintChoice && blocked ? FUSIONHUD_WORKSHOP_TILE_MISSING_MATERIALS : FUSIONHUD_WORKSHOP_TILE_BUILDABLE,
                nullptr, nullptr, saved.id == blueprintChoice);
    } else if (auto* ref = id == "lock" ? RefByID(lockTarget) : nullptr) {
        const auto level = lock::Level(*ref);
        for (std::size_t i = 0; i < kLockLevels.size(); ++i) {
            const bool remove = kLockLevels[i] == kNoLock;
            AddTile(*sink, {std::to_string(i), lock::Label(i), remove ? fusionhud::i18n::Text("$FusionHUD_RemoveLock", "Remove Lock") : Text("$LOCK", "Lock"),
                    ThumbOf(nullptr, lock::Recipe(i), nullptr)},
                !LockOptionApplies(i, level) ? FUSIONHUD_WORKSHOP_TILE_UNAVAILABLE :
                    lock::Affordable(i) ? FUSIONHUD_WORKSHOP_TILE_BUILDABLE : FUSIONHUD_WORKSHOP_TILE_MISSING_MATERIALS,
                nullptr, nullptr, i == lockChoice);
        }
    } else if (id == "layers") {
        const auto found = Layers();
        for (const auto& info : found)
            AddTile(*sink, {std::to_string(info.id), LayerLabel(info),
                        info.active ? fusionhud::i18n::Text("$FusionHUD_LayerActive", "Active") : fusionhud::i18n::Text("$FusionHUD_LayerMakeActive", "Make Active"), {}},
                info.hidden ? FUSIONHUD_WORKSHOP_TILE_UNAVAILABLE : FUSIONHUD_WORKSHOP_TILE_BUILDABLE, nullptr, nullptr, info.id == layerChoice);
        if (!found.empty() && found.size() <= layers::kMaxLayers)
            AddTile(*sink, {"new", fusionhud::i18n::Text("$FusionHUD_NewLayer", "New Layer"), fusionhud::i18n::Text("$FusionHUD_LayerCreate", "Create"), {}},
                FUSIONHUD_WORKSHOP_TILE_BUILDABLE, nullptr, nullptr, layerChoice == kNewLayer);
    } else if (id == "replace" && replaceTarget) {
        for (const auto index : replaceCandidates) {
            const auto& candidate = catalog.entries[index];
            AddTile(*sink, {std::to_string(index), candidate.label, fusionhud::i18n::Text("$FusionHUD_Replace", "Replace"), ThumbOf(candidate)},
                AvailableCount(candidate) ? FUSIONHUD_WORKSHOP_TILE_BUILDABLE : FUSIONHUD_WORKSHOP_TILE_MISSING_MATERIALS, nullptr,
                FormOf<RE::TESBoundObject>(candidate.object), index == replaceChoice);
        }
    }
}

void Card(void*, const FUSIONHUD_WorkshopState* state, FUSIONHUD_WorkshopCard* out, FUSIONHUD_WorkshopRowSink* rows)
{
    static std::string name, description;
    const auto category = Open(*state);
    const auto setName = [&](std::string text) {
        name = std::move(text);
        out->name = name.c_str();
        out->set |= FUSIONHUD_WORKSHOP_CARD_NAME;
    };
    const auto setDescription = [&](std::string text) {
        description = std::move(text);
        out->description = description.c_str();
        out->set |= FUSIONHUD_WORKSHOP_CARD_DESCRIPTION;
    };
    if (!state->modify && category == "blueprints") {
        const auto* saved = FindBlueprint(blueprints, blueprintChoice);
        if (!saved) return;
        std::vector<std::vector<std::pair<std::string, std::uint32_t>>> costs;
        const auto pieces = blueprint::Resolve(*saved, catalog);
        for (const auto* piece : pieces)
            if (piece) costs.push_back(RecipeCosts(*piece));
        setName(saved->name);
        const auto objects = saved->pieces.size();
        auto text = std::vformat(fusionhud::i18n::Text("$FusionHUD_BlueprintObjects", "{} objects"), std::make_format_args(objects));
        if (const auto unavailable = std::ranges::count(pieces, nullptr))
            text += std::vformat(fusionhud::i18n::Text("$FusionHUD_BlueprintUnavailable", " ({} unavailable)"), std::make_format_args(unavailable));
        setDescription(std::move(text));
        AddCosts(out, *rows, SumCosts(costs));
    } else if (grouping) {
        const auto count = blueprint::SelectionSize();
        if (auto* ref = RefByID(groupCursor); ref && ref->GetObjectReference())
            setName(std::string(RE::TESFullName::GetFullName(*ref->GetObjectReference())));
        else if (count) setName(fusionhud::i18n::Text("$FusionHUD_CreateBlueprint", "Create Blueprint"));
        if (count) setDescription(std::vformat(fusionhud::i18n::Text("$FusionHUD_BlueprintSelected", "{} selected"), std::make_format_args(count)));
        AddCosts(out, *rows, blueprint::SelectionCosts(catalog));
    } else if (category == "lock" && lockTarget && lockChoice < kLockLevels.size()) {
        setName(lock::Label(lockChoice));
        if (auto* ref = RefByID(lockTarget)) setDescription(lock::Describe(*ref));
        AddCosts(out, *rows, RecipeCosts(lock::Recipe(lockChoice)));
    } else if (auto* viewed = category == "lock" ? RefByID(lockViewed) : nullptr; viewed && viewed->GetObjectReference()) {
        setName(std::string(RE::TESFullName::GetFullName(*viewed->GetObjectReference())));
        setDescription(lock::Describe(*viewed));
    } else if (category == "layers" && state->modify) {
        if (layerChoice == kNewLayer) {
            setName(fusionhud::i18n::Text("$FusionHUD_NewLayer", "New Layer"));
            setDescription(fusionhud::i18n::Text("$FusionHUD_NewLayerHelp", "A new layer becomes the active one: what you build or move joins it."));
        } else if (const auto chosen = ChosenLayer()) {
            setName(LayerLabel(*chosen));
            const auto count = chosen->members;
            auto text = std::vformat(fusionhud::i18n::Text("$FusionHUD_LayerObjects", "{} objects"), std::make_format_args(count));
            if (chosen->active) text += "\n" + fusionhud::i18n::Text("$FusionHUD_LayerIsActive", "What you build or move joins this layer.");
            if (chosen->hidden) text += "\n" + fusionhud::i18n::Text("$FusionHUD_LayerIsHidden", "Hidden until you leave workshop mode.");
            setDescription(std::move(text));
        }
    } else if (category == "replace" && replaceTarget && replaceChoice < catalog.entries.size()) {
        const auto& choice = catalog.entries[replaceChoice];
        setName(choice.label);
        AddCosts(out, *rows, RecipeCosts(choice));
        const auto ratings = engine::RatingsOf(EngineEntry(choice));
        if (const auto power = PowerRequired(ratings)) AddRow(*rows, 1, GameSetting("sWorkshopRatingPower"), std::to_string(power), "camp.category.power");
        for (const auto& produced : ProducedRows(ratings))
            AddRow(*rows, 2, GameSetting(produced.setting), produced.amount, produced.power ? "camp.category.power" : nullptr);
    }
}

void Frame(void*, const FUSIONHUD_WorkshopState* state, FUSIONHUD_WorkshopFrame* out, FUSIONHUD_WorkshopHintSink* hints)
{
    blueprint::Preview(!state->modify && Open(*state) == "blueprints" ? blueprintChoice : 0, catalog);

    static std::string text, title;
    static std::array<std::string, 2> help;
    static std::vector<std::string> list;
    static std::vector<const char*> listRows;
    text = Clock::now() < messageUntil ? message : std::string{};
    {
        const std::lock_guard lock(nameMutex);
        if (naming) {
            const auto typed = naming->typed + "_";
            text = std::vformat(naming->prompt, std::make_format_args(typed));
        }
    }
    if (!text.empty()) fusionhud::Claim(out, FUSIONHUD_WORKSHOP_MESSAGE, &FUSIONHUD_WorkshopFrame::message, text.c_str());
    // While a blueprint is placed the budget bar shows the budget it is placed into: FO4 can't price the placement
    // before building.
    if (blueprint::Placing()) fusionhud::Claim(out, FUSIONHUD_WORKSHOP_BLUEPRINT_BUDGET, &FUSIONHUD_WorkshopFrame::blueprintBudget, engine::Budget());
    const bool camera = camera::IsActive(), cameraKeys = camera && !camera::MenuControlsActive();
    if (camera) {
        help = cameraKeys ? CameraHelp(fusionui::PromptDevice(state->gamepad ? fusionui::Device::Gamepad : fusionui::Device::KeyboardMouse) == fusionui::Device::Gamepad) : std::array<std::string, 2>{};
        out->passInput = cameraKeys;
        out->helpTop = help[0].c_str();
        out->helpBottom = help[1].c_str();
        out->cameraDot = 1;
        out->set |= FUSIONHUD_WORKSHOP_PASS_INPUT;
    }
    if (grouping && blueprintSaving) {
        title = fusionhud::i18n::Text("$FusionHUD_MyBlueprints", "MY BLUEPRINTS");
        list = {Text("$NEW", "NEW")};
        for (const auto& saved : blueprints.blueprints) list.push_back(saved.name);
        listRows.clear();
        for (const auto& row : list) listRows.push_back(row.c_str());
        out->listTitle = title.c_str();
        out->listCount = static_cast<std::uint32_t>(listRows.size());
        out->listRows = listRows.data();
        out->set |= FUSIONHUD_WORKSHOP_LIST;
        return;
    }

    const auto hint = [&](const char* id, const char* event, std::uint32_t keyboard, const char* gamepad, const std::string& label,
                          bool enabled = true) {
        const FUSIONHUD_WorkshopHint shown{sizeof(shown), id, event, keyboard, nullptr, gamepad, label.c_str(), enabled};
        hints->add(hints->host, &shown);
    };
    if (grouping) {
        fusionhud::Claim(out, FUSIONHUD_WORKSHOP_HOST_HINTS, &FUSIONHUD_WorkshopFrame::hostHints, 0);
        const auto count = blueprint::SelectionSize();
        auto* ref = RefByID(groupCursor);
        const bool looking = ref && !replace::Active(), selected = groupCursor && blueprint::Selected(groupCursor);
        const bool joins = looking && blueprint::Refusal(*ref, catalog).empty();
        hint("toggle", "Accept", 0, nullptr, selected ? fusionhud::i18n::Text("$FusionHUD_Deselect", "Deselect") : Text("$SELECT", "Select"), looking && (selected || joins));
        hint("structure", "XButton", 0, nullptr, fusionhud::i18n::Text("$FusionHUD_SelectStructure", "Select Structure"), joins);
        hint("grow", nullptr, HotkeyVk("workshopGrowSelectionKey"), PadHintName(keybinds::Pad("workshopGrowSelectionKey")),
             fusionhud::i18n::Text("$FusionHUD_GrowSelection", "Grow Selection"), count > 0);
        hint("create", "YButton", 0, nullptr, fusionhud::i18n::Text("$FusionHUD_CreateBlueprint", "Create Blueprint"), count > 0);
        if (count) hint("clear", "Cancel", 0, nullptr, fusionhud::i18n::Text("$FusionHUD_Clear", "Clear"));
    } else if (state->modify && Open(*state) == "layers") {
        if (const auto chosen = layerChoice == kNewLayer ? std::nullopt : ChosenLayer()) {
            hint("layerhide", "XButton", 0, nullptr,
                chosen->hidden ? fusionhud::i18n::Text("$FusionHUD_LayerShow", "Show") : fusionhud::i18n::Text("$FusionHUD_LayerHide", "Hide"));
            hint("layername", "YButton", 0, nullptr, fusionhud::i18n::Text("$FusionHUD_LayerRename", "Rename"), chosen->id != layers::kDefault);
        }
    } else if (!state->modify && Open(*state) == "blueprints" && blueprintChoice) {
        hint("bpname", "XButton", 0, nullptr, fusionhud::i18n::Text("$FusionHUD_LayerRename", "Rename"));
        hint("delete", "YButton", 0, nullptr, fusionhud::i18n::Text("$FusionHUD_DeleteBlueprint", "Delete Blueprint"));
    }
    // shortcut: the menu matches a hint's key without its modifiers; a Ctrl+Z bind also fires on Z.
    const auto shortcut = [&](const char* id, const char* keyId, const std::string& label) {
        const auto key = HotkeyVk(keyId);
        const auto* pad = PadHintName(keybinds::Pad(keyId));
        if (key || pad) hint(id, nullptr, key, pad, label);
    };
    if (settings::Effective()->GetBool("Workshop", "bUndo", false) && !state->holding && !blueprint::Placing() && !replace::Active()) {
        if (journal::UndoCount()) shortcut("undo", "workshopUndoKey", fusionhud::i18n::Text("$FusionHUD_Undo", "Undo"));
        if (journal::RedoCount()) shortcut("redo", "workshopRedoKey", fusionhud::i18n::Text("$FusionHUD_Redo", "Redo"));
    }
    if (settings::Effective()->GetBool("Workshop", "bClone", false) && !grouping && !blueprint::Placing() && !replace::Active() && CloneSource(*state))
        shortcut("clone", "workshopCloneKey", fusionhud::i18n::Text("$FusionHUD_Clone", "Clone"));
    if (settings::Effective()->GetBool("Workshop", "bBuildCamera", true)) {
        const auto toggle = HotkeyVk("buildCameraAltKey");
        hint("camera", nullptr, toggle ? toggle : HotkeyVk("buildCameraKey"), PadHintName(keybinds::Pad("buildCameraKey")),
             fusionhud::i18n::Text("$FusionHUD_ToggleCamera", "Toggle Camera"));
        if (camera)
            hint("controls", nullptr, HotkeyVk("buildCameraControlsKey"), PadHintName(keybinds::Pad("buildCameraControlsKey")),
                 cameraKeys ? fusionhud::i18n::Text("$FusionHUD_MenuControls", "Menu Controls") : fusionhud::i18n::Text("$FusionHUD_CameraControls", "Camera Controls"));
    }
}

int32_t Action(void*, const FUSIONHUD_WorkshopState* state, int32_t action, const char* id, uint32_t value)
{
    switch (action) {
    case FUSIONHUD_WORKSHOP_OPEN: Begin(); return 1;
    case FUSIONHUD_WORKSHOP_CLOSE: End(); return 1;
    case FUSIONHUD_WORKSHOP_CATEGORY: return 0;
    case FUSIONHUD_WORKSHOP_SELECT:
    case FUSIONHUD_WORKSHOP_ACTIVATE: return Act(Open(*state), action, id);
    case FUSIONHUD_WORKSHOP_HINT: return Hint(*state, id ? id : "");
    case FUSIONHUD_WORKSHOP_LIST_ACCEPT: SaveBlueprint(value); return 1;
    case FUSIONHUD_WORKSHOP_LIST_CANCEL:
        blueprintSaving = false;
        overwriteArmed = 0;
        return 1;
    case FUSIONHUD_WORKSHOP_PLACED: {
        const auto recipe = Identity(static_cast<const RE::TESForm*>(state->recipe));
        const auto object = Identity(static_cast<const RE::TESForm*>(state->object));
        const auto positions = Positions(catalog.byObject, object);
        const auto built = std::ranges::find_if(positions, [&](auto at) { return catalog.entries[at].recipe == recipe; });
        if (state->modify || built == positions.end()) return 0;
        const std::lock_guard lock(historyMutex);
        history.recent.Record(catalog.entries[*built]);
        return 1;
    }
    default: return 0;
    }
}
}

bool Placing() { return replace::Active() || blueprint::Placing(); }

void RecordUndo() { journal::SetLimit(settings::Effective()->GetBool("Workshop", "bUndo", false) ? kUndoSteps : 0); }

void SyncSessionEffects() { fusionframework::workshop::session::Set(SessionEffects()); }

void Install()
{
    lock::Install();
    journal::SetPlacer(PlacePieces);
    if (LayersOn()) layers::List(nullptr, 0);
    RecordUndo();
    fusionframework::workshop::session::Set(SessionEffects());
    if (!camera::Install()) spdlog::error("workshop: the build camera could not hook in");
    FUSIONHUD_Provider provider{};
    provider.size = sizeof(provider);
    provider.name = "FusionHUD.Workshop";
    provider.workshopCategories = Categories;
    provider.workshopTiles = Tiles;
    provider.workshopCard = Card;
    provider.workshopFrame = Frame;
    provider.workshopAction = Action;
    providers::Register(&provider);
}

void Tick(float seconds)
{
    if (!open) return;
    replace::Tick(seconds);
    AdvanceClone();
    blueprint::Tick(seconds, grouping, groupCursor);
}

void BeforeLoad()
{
    blueprint::Stop("a game is loading");
    camera::Reset();
}

void BeforeSave()
{
    camera::BeforeSave();
    blueprint::BeforeSave();
}

void Save(const F4SE::SerializationInterface* serial)
{
    blueprint::Save(serial);
    const std::lock_guard lock(historyMutex);
    if (unreadableHistory) {
        if (serial->OpenRecord(kHistoryRecord, unreadableHistory->first))
            serial->WriteRecordData(unreadableHistory->second.data(), static_cast<std::uint32_t>(unreadableHistory->second.size()));
        return;
    }
    if (history.recent.entries.empty()) return;
    const auto bytes = EncodeHistory(history).dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    if (!serial->OpenRecord(kHistoryRecord, kHistoryVersion) || !serial->WriteRecordData(bytes.data(), static_cast<std::uint32_t>(bytes.size())))
        spdlog::error("workshop: failed to save recent builds");
}

bool LoadRecord(const F4SE::SerializationInterface* serial, std::uint32_t type, std::uint32_t version, std::uint32_t length)
{
    if (blueprint::LoadRecord(serial, type, version, length)) return true;
    if (type != kHistoryRecord) return false;
    // Twenty recent builds stay far under this: a longer record is damaged, too long to allocate or keep.
    if (length > 65536) {
        spdlog::error("workshop: recent builds record ({} bytes) damaged; dropped", length);
        return true;
    }
    std::string bytes(length, '\0');
    const auto read = serial->ReadRecordData(bytes.data(), length);
    const auto decoded = version == kHistoryVersion && read == length ? DecodeHistory(nlohmann::json::parse(bytes, nullptr, false)) : std::nullopt;
    const std::lock_guard lock(historyMutex);
    if (decoded) history = *decoded;
    else {
        // A record that failed to load is written back unchanged, never replaced.
        spdlog::error("workshop: recent builds record (version {}, {} bytes) unreadable; kept unchanged", version, length);
        unreadableHistory = std::pair{version, std::move(bytes)};
    }
    return true;
}

void Revert()
{
    blueprint::Revert();
    const std::lock_guard lock(historyMutex);
    history = {};
    unreadableHistory.reset();
}
}
