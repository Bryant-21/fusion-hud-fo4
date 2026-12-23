#pragma once
#include "fusionui/Abi.h"

#include <imgui.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace RE { class ButtonEvent; }

// Fusion HUD's keys on the shared Keybindings page (FusionUI.toml [Hotkeys]). Each action is two hotkeys: `id` for the
// keyboard and `id`+"Pad" for the controller; the player may put any key or button on either, or clear it.
namespace fusionhud::keybinds {
    inline constexpr const char* kProvider = "FusionHUD";
    inline constexpr std::uint32_t kNoPad = 0xFFFFFFFFu;

    struct Spec {
        const char* id;
        std::string label;
        int key{};                    // Win32 virtual key; 0 unbound
        int modifiers{};              // Shift 1, Ctrl 2, Alt 4
        std::uint32_t pad = kNoPad;   // FUSIONUI_PAD_*
        std::vector<std::string> contexts;
        std::string when;
    };
    void Add(Spec spec);
    // The key a "<virtual key>,<modifiers>" FusionHUD.toml setting held before it moved to the Keybindings page.
    std::pair<int, int> CarriedKey(const char* section, const char* key, const char* fallback);

    // Every Fusion HUD key; game data ready, before any feature installs. The areas below define their own.
    void RegisterAll();
    void RegisterWorkshopKeys();
    void RegisterTradeKeys();
    void RegisterMenuKeys();

    std::string PadId(const char* id);
    // The keyboard hotkey: virtual key and modifiers; {0, 0} when unbound or bound to a mouse or pad button.
    std::pair<int, int> Key(const char* id);
    // The controller hotkey as a FUSIONUI_PAD_*, kNoPad when unbound or not a pad button.
    std::uint32_t Pad(const char* id);
    // The controller hotkey as a button hint's gamepad name ("Xenon_Y"); empty when it has none.
    std::string_view PadName(const char* id);
    // "Ctrl+F" for hints; empty when the keyboard hotkey is unbound.
    std::string KeyName(const char* id);
    // The controller hotkey's name for plain text ("L3"); empty when unbound.
    std::string PadText(const char* id);

    // Game input: the event is either hotkey's key or button. A keyboard key with no modifiers fires whatever is held;
    // one with modifiers needs exactly those.
    bool Is(const RE::ButtonEvent& event, const char* id);
    bool Pressed(const RE::ButtonEvent& event, const char* id);  // Is() and just pressed

    // ImGui menus, this frame.
    ImGuiKey ImKey(const char* id);  // the keyboard hotkey's ImGuiKey, None when it has none
    ImGuiKey ImPad(const char* id);  // the controller hotkey's ImGuiKey
    bool KeyPressed(const char* id);
    bool PadPressed(const char* id);
    bool ImPressed(const char* id);  // either
    bool ImReleased(const char* id);
    // Any Fusion HUD hotkey is held down.
    bool AnyHeld();

    // The keyboard and controller editors side by side, for a settings row. True while one waits for a key.
    bool Editors(const char* id);
}
