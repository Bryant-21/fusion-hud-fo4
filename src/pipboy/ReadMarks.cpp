#include "pch.h"
#include "GameIDs.h"
#include "fusionframework/Hooks.h"
#include "fusionui/Keybindings.h"
#include "fusionui/fo4/MenuRefs.h"
#include "hud/Keybinds.h"
#include "hud/InputHandlers.h"
#include "hud/Pull.h"
#include "hud/Settings.h"
#include "hud/UiText.h"
#include "lists/Lists.h"
#include "lists/Parts.h"
#include "lists/Typing.h"
#include "pipboy/Parts.h"
#include "pipboy/core/Keys.h"
#include "pipboy/core/ReadMarks.h"

#include <array>
#include <mutex>

// A pinned item (State::Marked) stays bright and is never read by use. Kept per save in Fusion HUD's co-save ('FHUD',
// record 'READ', saved and loaded by NewItems.cpp), keyed by plugin name and local id.
namespace fusionhud::pipboy::readmarks {
namespace {
namespace rules = core::readmarks;
namespace menurefs = fusionui::fo4::menurefs;
using rules::Action;
using rules::State;

std::mutex g_mutex;
rules::Marks g_marks;
std::vector<rules::Entry> g_absent;  // saved entries of plugins not loaded now: written back so they return with the plugin

struct Options {
    bool enabled{};
    double alpha{1};
    std::string readSuffix, markedSuffix;
    keys::Chord toggle, mark;
};

// Read each call: settings::Effective() is a cached snapshot rebuilt when the settings page writes, so a change applies
// once the settings close.
Options Current()
{
    const auto config = settings::Effective();
    const auto list = lists::Settings();
    Options options;
    options.enabled = config->GetBool("ReadTracking", "bEnabled", true) && list.enabled && list.pipboy;
    options.alpha = rules::Alpha(config->GetInt("ReadTracking", "iReadOpacity", 50));
    // The shipped English default shows translated; text the player typed shows as typed.
    options.readSuffix = config->GetString("ReadTracking", "sReadSuffix", " (Read)");
    if (options.readSuffix == " (Read)") options.readSuffix = " " + i18n::Text("$FusionHUD_ReadSuffix", "(Read)");
    options.markedSuffix = config->GetString("ReadTracking", "sMarkedSuffix", " (Pinned)");
    if (options.markedSuffix == " (Pinned)") options.markedSuffix = " " + i18n::Text("$FusionHUD_PinnedSuffix", "(Pinned)");
    const auto chord = [](const char* id) {
        const auto [vk, modifiers] = keybinds::Key(id);
        return keys::Chord{vk, modifiers};
    };
    options.toggle = chord("readToggleKey");
    options.mark = chord("readMarkKey");
    return options;
}

// Notes, magazines and books are BOOK forms; every kind of holotape is a NOTE.
bool Readable(const RE::TESForm* object)
{
    return object && (object->Is(RE::ENUM_FORM_ID::kBOOK) || object->Is(RE::ENUM_FORM_ID::kNOTE));
}

bool Apply(Action action)
{
    const auto stack = itemlocks::PipboyStack();
    if (!stack || !Readable(stack->object)) return false;
    {
        std::lock_guard lock(g_mutex);
        g_marks.Apply(stack->object->formID, action);
    }
    pipboylist::Touch();
    return true;
}

void Used(const RE::TESBoundObject* object)
{
    if (!object || !Current().enabled) return;
    bool changed;
    {
        std::lock_guard lock(g_mutex);
        const auto before = g_marks.Get(object->formID);
        changed = g_marks.Apply(object->formID, Action::Used) != before;
    }
    if (changed) pipboylist::Touch();
}

using ReadItemFn = bool (*)(RE::TESBoundObject*, std::uint32_t, std::uint32_t, bool&);
using PlayHolotapeFn = void (*)(RE::TESBoundObject*);
ReadItemFn g_readItem{};
PlayHolotapeFn g_playHolotape{};

bool ReadItem(RE::TESBoundObject* object, std::uint32_t handle, std::uint32_t stack, bool& consumed)
{
    const bool read = g_readItem(object, handle, stack, consumed);
    if (read) Used(object);
    return read;
}

void PlayHolotape(RE::TESBoundObject* object)
{
    g_playHolotape(object);
    Used(object);
}

int HeldModifiers()
{
    const auto down = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; };
    return (down(VK_SHIFT) ? 1 : 0) | (down(VK_CONTROL) ? 2 : 0) | (down(VK_MENU) ? 4 : 0);
}

class Keys : public RE::BSInputEventUser {
    bool ShouldHandleEvent(const RE::InputEvent* event) override
    {
        return event && event->eventType == RE::INPUT_EVENT_TYPE::kButton && event->device == RE::INPUT_DEVICE::kKeyboard;
    }
    void OnButtonEvent(const RE::ButtonEvent* event) override
    {
        if (!event || event->disabled || !event->QJustPressed() || !menurefs::IsOpen<RE::PipboyMenu>() ||
            lists::typing::Active(lists::typing::Target::Pipboy))
            return;
        const auto options = Current();
        if (!options.enabled) return;
        const int vk = static_cast<int>(event->GetBSButtonCode());
        const int held = HeldModifiers();
        const auto action = keys::Fires(options.toggle, vk, held) ? std::optional{Action::ToggleRead}
                            : keys::Fires(options.mark, vk, held) ? std::optional{Action::ToggleMark}
                                                                  : std::nullopt;
        if (action && Apply(*action)) const_cast<RE::ButtonEvent*>(event)->disabled = true;
    }
} g_keys;

std::string KeyText(keys::Chord chord) { return keys::ChordText(chord, fusionui::keys::KeyName(fusionui::keys::FromVirtualKey(static_cast<unsigned>(chord.vk)))); }
}

std::uint32_t StateOf(std::uint32_t formID)
{
    std::lock_guard lock(g_mutex);
    return static_cast<std::uint32_t>(g_marks.Get(formID));
}

Look CurrentLook()
{
    const auto options = Current();
    return {options.enabled, options.alpha, options.readSuffix, options.markedSuffix};
}

void AddHints(std::vector<pull::Hotkey>& hotkeys)
{
    const auto options = Current();
    if (!options.enabled || (!options.toggle.vk && !options.mark.vk)) return;
    const auto stack = itemlocks::PipboyStack();
    if (!stack || !Readable(stack->object)) return;
    const auto state = static_cast<State>(StateOf(stack->object->formID));
    if (options.toggle.vk)
        hotkeys.push_back({.provider = "FusionHUD", .id = "read", .key = KeyText(options.toggle),
                           .label = state == State::Read ? i18n::Text("$FusionHUD_MarkUnread", "Mark Unread") : i18n::Text("$FusionHUD_MarkRead", "Mark Read"),
                           .enabled = true});
    if (options.mark.vk)
        hotkeys.push_back({.provider = "FusionHUD", .id = "mark", .key = KeyText(options.mark),
                           .label = state == State::Marked ? i18n::Text("$FusionHUD_Unpin", "Unpin") : i18n::Text("$FusionHUD_Pin", "Pin"),
                           .enabled = true});
}

bool Press(std::string_view id)
{
    if (id == "read") return Apply(Action::ToggleRead);
    if (id == "mark") return Apply(Action::ToggleMark);
    return false;
}

void Install()
{
    static bool installed{};
    if (std::exchange(installed, true)) return;
    const std::array hooks{fusionframework::hooks::Hook{ids::ReadMarks::ReadItem, reinterpret_cast<void*>(&ReadItem), reinterpret_cast<void**>(&g_readItem)},
                           fusionframework::hooks::Hook{ids::ReadMarks::PlayHolotape, reinterpret_cast<void*>(&PlayHolotape),
                                                        reinterpret_cast<void**>(&g_playHolotape)}};
    if (!fusionframework::hooks::Install(hooks, "read tracking"))
        spdlog::error("read tracking: reading through the Pip-Boy does not mark items read; the keys still do");
    inputhandlers::Register(&g_keys);
    spdlog::info("read tracking: installed ([ReadTracking])");
}

void Save(const F4SE::SerializationInterface* serial)
{
    std::vector<rules::Entry> entries;
    auto* data = RE::TESDataHandler::GetSingleton();
    {
        std::lock_guard lock(g_mutex);
        entries = g_absent;
        for (const auto& [formID, state] : g_marks.All()) {
            const auto key = rules::Split(formID);
            const RE::TESFile* file = !data ? nullptr
                                      : key.kind == rules::FormKey::Kind::Full ? data->LookupLoadedModByIndex(static_cast<std::uint8_t>(key.index))
                                      : key.kind == rules::FormKey::Kind::Light ? data->LookupLoadedLightModByIndex(static_cast<std::uint16_t>(key.index))
                                                                                : nullptr;
            if (key.kind != rules::FormKey::Kind::Runtime && !file) continue;
            entries.push_back({file ? std::string(file->GetFilename()) : std::string{}, key.local, state});
        }
    }
    const auto bytes = rules::Encode(entries);
    if (!serial->OpenRecord(kRecord, kVersion) || !serial->WriteRecordData(bytes.data(), static_cast<std::uint32_t>(bytes.size())))
        spdlog::error("read tracking: could not save the read items");
}

void Load(const F4SE::SerializationInterface* serial, std::uint32_t version, std::uint32_t length)
{
    // Far past any real record: a damaged length is refused before it allocates.
    const bool fits = version == kVersion && length <= 64u << 20;
    std::vector<std::uint8_t> bytes(fits ? length : 0);
    if (!fits || (length && serial->ReadRecordData(bytes.data(), length) != length)) {
        spdlog::error("read tracking: invalid co-save record; read items start empty");
        return;
    }
    const auto entries = rules::Decode(bytes);
    if (!entries) {
        spdlog::error("read tracking: corrupt co-save record; read items start empty");
        return;
    }
    auto* data = RE::TESDataHandler::GetSingleton();
    std::lock_guard lock(g_mutex);
    for (const auto& entry : *entries) {
        if (entry.plugin.empty()) {
            if (Readable(RE::TESForm::GetFormByID(entry.local))) g_marks.Set(entry.local, entry.state);
            continue;
        }
        const auto* file = data ? data->LookupModByName(entry.plugin) : nullptr;
        if (!file || file->compileIndex == 0xFF) {
            g_absent.push_back(entry);
            continue;
        }
        const bool light = file->IsLight();
        const auto formID = rules::Join({light ? rules::FormKey::Kind::Light : rules::FormKey::Kind::Full,
                                         static_cast<std::uint32_t>(light ? file->smallFileCompileIndex : file->compileIndex), entry.local});
        if (Readable(RE::TESForm::GetFormByID(formID))) g_marks.Set(formID, entry.state);
    }
}

void Revert()
{
    std::lock_guard lock(g_mutex);
    g_marks.Clear();
    g_absent.clear();
}
}
