#include "pch.h"
#include "hud/HintKeys.h"

#include "client/InputMap.h"
#include "fusionui/fo4/MenuRefs.h"
#include "fusionui/fo4/Style.h"
#include <RE/C/ControlMap.h>
#include <RE/U/UI.h>
#include <array>
#include <set>

namespace fusionhud::hintkeys {
    namespace {
        // The gameplay controls the Pip-Boy, Inspect and the benches read beside the menu ones; the number keys pick a Favorites
        // slot in the Pip-Boy. I, J, K, M and O open it on a page but do nothing in it.
        bool MenusRead(std::string_view event) {
            static constexpr std::array<std::string_view, 8> kEvents{"Forward",  "Back",   "StrafeLeft",    "StrafeRight",
                                                                     "Activate", "Pipboy", "PrimaryAttack", "Pause"};
            return event.starts_with("Quickkey") || std::ranges::find(kEvents, event) != kEvents.end();
        }
    }

    std::vector<std::uint32_t> MenuKeys() {
        using Context = RE::UserEvents::INPUT_CONTEXT_ID;
        std::vector<std::uint32_t> keys;
        if (const auto* map = RE::ControlMap::GetSingleton())
            for (const auto context : {Context::kMainGameplay, Context::kBasicMenuNav, Context::kThumbNav, Context::kVirtualController,
                                       Context::kCursor, Context::kLThumbCursor})
                if (const auto* controls = map->controlMaps[std::to_underlying(context)])
                    for (const auto& mapping : controls->deviceMappings[std::to_underlying(RE::INPUT_DEVICE::kKeyboard)])
                        if (context != Context::kMainGameplay || MenusRead(mapping.eventID.c_str()))
                            keys.push_back(static_cast<std::uint32_t>(mapping.inputKey));
        return keys;
    }

    void InstallAcceptKey() {
        fusionui::fo4::SetAcceptKeyResolver([] {
            const auto* map = RE::ControlMap::GetSingleton();
            const auto code = map ? map->GetMappedKey("Activate", RE::INPUT_DEVICE::kKeyboard) : RE::ControlMap::kInvalid;
            return code == RE::ControlMap::kInvalid ? ImGuiKey_None : fusionui::client::KeyFromVk(code);
        });
    }

    bool Typing() {
        const auto* map = RE::ControlMap::GetSingleton();
        return map && map->byTextEntryCount > 0;
    }

    bool MenuLetters::Allowed() {
        DWORD pid{};
        ::GetWindowThreadProcessId(::GetForegroundWindow(), &pid);
        return pid == ::GetCurrentProcessId() && RE::UI::GetSingleton() && !fusionui::fo4::menurefs::IsOpen("DearModdingUI_Menu") &&
               !Typing() && !(::GetAsyncKeyState(VK_CONTROL) & 0x8000) &&
               !(::GetAsyncKeyState(VK_MENU) & 0x8000) && !(::GetAsyncKeyState(VK_SHIFT) & 0x8000);
    }

    namespace {
        bool HasHotkeyHost() {
            static const bool loaded = ::GetModuleHandleW(L"DearModdingUI.dll") != nullptr;
            return loaded;
        }
    }

    bool MenuLetters::Event(std::uint32_t key) {
        if (key < 'A' || key > 'Z' || !HasHotkeyHost()) return true;
        if (!tracked_[key] || held_[key]) return false;
        held_.set(key);
        pending_.reset(key);
        return true;
    }

    MenuLetters::Keys MenuLetters::Sample(Keys assigned) {
        if (!HasHotkeyHost()) return {};
        Keys down;
        for (int key = 'A'; key <= 'Z'; ++key)
            if (assigned[key] && (::GetAsyncKeyState(key) & 0x8000)) down.set(key);
        // Give MenuControls a frame to deliver the edge before taking a held key.
        const auto fresh = down & tracked_ & ~held_;
        const auto fire = fresh & pending_;
        pending_ = fresh & ~fire;
        held_ = down & (held_ | fire | ~tracked_);
        tracked_ = assigned;
        return fire;
    }

    void LogClash(const std::string& mod, const std::string& id, std::string_view key, std::string_view winner) {
        static std::set<std::string> logged;
        if (logged.insert(std::format("{}.{} {}", mod, id, key)).second)
            spdlog::warn("hint keys: {}'s \"{}\" button does not get {}, {} uses it. A click on the button still works.", mod, id, key, winner);
    }
}
