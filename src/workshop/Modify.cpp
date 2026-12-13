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
#include "hud/Providers.h"
#include "hud/Settings.h"
#include "hud/UiText.h"
#include "pipboy/core/Keys.h"
#include "fusionframework/Translations.h"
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
using Clock = std::chrono::steady_clock;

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

std::array<std::string, 2> CameraHelp(bool gamepad)
{
    if (gamepad) {
        using fusionui::padtext::Token;
        const auto move = Token(FUSIONUI_PAD_LS, "LS"), look = Token(FUSIONUI_PAD_RS, "RS"), up = Token(FUSIONUI_PAD_DPAD_UP, "D-pad Up"),
                   down = Token(FUSIONUI_PAD_DPAD_DOWN, "Down"), speed = Token(FUSIONUI_PAD_DPAD_RIGHT, "D-pad Right");
        return {std::vformat(fusionhud::i18n::Text("$FusionHUD_CameraMoveLook", "MOVE: {}   LOOK: {}"), std::make_format_args(move, look)),
            std::vformat(fusionhud::i18n::Text("$FusionHUD_CameraRiseFallSpeed", "RISE / FALL: {} / {}   SPEED: {}"), std::make_format_args(up, down, speed))};
    }
    const auto* map = RE::ControlMap::GetSingleton();
    const auto key = [&](std::string_view event) {
        const auto code = map ? map->GetMappedKey(event, RE::INPUT_DEVICE::kKeyboard) : RE::ControlMap::kInvalid;
        return KeyName(code == RE::ControlMap::kInvalid ? 0 : code);
    };
    const auto forward = key("Forward"), back = key("Back"), left = key("StrafeLeft"), right = key("StrafeRight"), sprint = key("Sprint");
    const auto rise = KeyName(VK_LMENU), fall = KeyName(VK_LCONTROL);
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

void Begin()
{
    open = true;
    catalog = {};
    Forget();
    replaceTarget = lockTarget = lockViewed = groupCursor = 0;
    replaceChoice = UINT32_MAX;
    replaceCandidates.clear();
    lockChoice = overwriteArmed = 0;
    blueprintChoice = 0;
    blueprintSaving = grouping = false;
    message.clear();
}

void End()
{
    open = false;
    replace::Abort("the menu closed");
    blueprint::Stop("the menu closed");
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

bool Hint(std::string_view hint)
{
    std::string failure;
    if (hint == "camera" || hint == "controls") return true;  // the build camera's own input reads these keys
    if (hint == "delete") return blueprint::Delete(blueprintChoice), true;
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
        hint("grow", nullptr, 'T', "RB", fusionhud::i18n::Text("$FusionHUD_GrowSelection", "Grow Selection"), count > 0);
        hint("create", "YButton", 0, nullptr, fusionhud::i18n::Text("$FusionHUD_CreateBlueprint", "Create Blueprint"), count > 0);
        if (count) hint("clear", "Cancel", 0, nullptr, fusionhud::i18n::Text("$FusionHUD_Clear", "Clear"));
    } else if (!state->modify && Open(*state) == "blueprints" && blueprintChoice) {
        hint("delete", "YButton", 0, nullptr, fusionhud::i18n::Text("$FusionHUD_DeleteBlueprint", "Delete Blueprint"));
    }
    if (settings::Effective()->GetBool("Workshop", "bBuildCamera", true)) {
        hint("camera", nullptr, 'V', "Back", fusionhud::i18n::Text("$FusionHUD_ToggleCamera", "Toggle Camera"));
        if (camera)
            hint("controls", nullptr, static_cast<std::uint32_t>(pipboy::keys::ParseKey(settings::Effective()->GetString("Workshop", "sBuildCameraControlsKey", "121,0"))),
                "LS", cameraKeys ? fusionhud::i18n::Text("$FusionHUD_MenuControls", "Menu Controls") : fusionhud::i18n::Text("$FusionHUD_CameraControls", "Camera Controls"));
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
    case FUSIONHUD_WORKSHOP_HINT: return Hint(id ? id : "");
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

void Install()
{
    lock::Install();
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
