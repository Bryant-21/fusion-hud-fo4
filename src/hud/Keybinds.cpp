#include "hud/Keybinds.h"
#include "client/InputMap.h"
#include "fusionui/Keybindings.h"
#include "pipboy/core/HotkeyPads.h"

#include <algorithm>
#include <array>
#include <mutex>

namespace fusionhud::keybinds {
    namespace keys = fusionui::keys;

    namespace {
        std::mutex g_idsMutex;
        std::vector<std::string> g_ids;

        // Keybindings codes 266..281 are the XInput buttons in FromGamepadMask's order.
        constexpr std::array<std::uint32_t, 16> kPadOfCode{FUSIONUI_PAD_DPAD_UP, FUSIONUI_PAD_DPAD_DOWN, FUSIONUI_PAD_DPAD_LEFT, FUSIONUI_PAD_DPAD_RIGHT,
                                                           FUSIONUI_PAD_START, FUSIONUI_PAD_BACK, FUSIONUI_PAD_LS, FUSIONUI_PAD_RS,
                                                           FUSIONUI_PAD_LB, FUSIONUI_PAD_RB, FUSIONUI_PAD_A, FUSIONUI_PAD_B,
                                                           FUSIONUI_PAD_X, FUSIONUI_PAD_Y, FUSIONUI_PAD_LT, FUSIONUI_PAD_RT};

        int CodeOfPad(std::uint32_t pad) {
            for (std::size_t i = 0; i < kPadOfCode.size(); ++i)
                if (kPadOfCode[i] == pad) return 266 + static_cast<int>(i);
            return 0;
        }

        std::uint32_t PadOfCode(int code) { return code >= 266 && code <= 281 ? kPadOfCode[static_cast<std::size_t>(code - 266)] : kNoPad; }

        void Register(const char* id, const std::string& label, int key, int modifiers, const std::vector<std::string>& contexts,
                      const std::string& when) {
            keys::RegisterHandledHotkey(kProvider, "Fusion HUD", {id, label, key, modifiers}, [contexts, when](keys::Binding& binding) {
                binding.trigger = "press";
                binding.contexts = contexts;
                binding.conditions = when;
            });
        }

        int ImModifiers() {
            const auto& io = ImGui::GetIO();
            return (io.KeyShift ? 1 : 0) | (io.KeyCtrl ? 2 : 0) | (io.KeyAlt ? 4 : 0);
        }

        ImGuiKey ImOf(int code) {
            if (code >= 266) return fusionui::client::KeyFromPad(PadOfCode(code));
            return code > 0 && code < 256 ? fusionui::client::KeyFromVk(static_cast<std::uint32_t>(code)) : ImGuiKey_None;
        }

        // shortcut: mouse buttons bound to a hotkey do not fire in ImGui menus; add ImGui::IsMouseClicked if players ask.
        bool ImFired(std::pair<int, int> hotkey, bool released) {
            const auto key = ImOf(hotkey.first);
            if (key == ImGuiKey_None || (hotkey.first < 256 && hotkey.second && hotkey.second != ImModifiers())) return false;
            return released ? ImGui::IsKeyReleased(key) : ImGui::IsKeyPressed(key, false);
        }
    }

    void Add(Spec spec) {
        {
            std::scoped_lock lock(g_idsMutex);
            g_ids.emplace_back(spec.id);
        }
        const auto pad = PadId(spec.id);
        Register(spec.id, spec.label, spec.key, spec.modifiers, spec.contexts, spec.when);
        Register(pad.c_str(), spec.label, CodeOfPad(spec.pad), 0, spec.contexts, spec.when);
    }

    std::string PadId(const char* id) { return std::string(id) + "Pad"; }

    std::pair<int, int> Key(const char* id) {
        const auto hotkey = keys::CurrentHotkey(kProvider, id);
        return hotkey.first > 0 && hotkey.first < 256 ? hotkey : std::pair{0, 0};
    }

    std::uint32_t Pad(const char* id) { return PadOfCode(keys::CurrentHotkey(kProvider, PadId(id).c_str()).first); }

    std::string_view PadName(const char* id) { return pipboy::hotkeypads::Name(pipboy::hotkeypads::FromGlyph(Pad(id))); }

    std::string KeyName(const char* id) {
        const auto [key, modifiers] = Key(id);
        if (!key) return {};
        keys::Binding binding;
        binding.key = keys::FromVirtualKey(static_cast<unsigned>(key));
        binding.modifiers = modifiers;
        return keys::ChordName(binding);
    }

    std::string PadText(const char* id) {
        const auto code = keys::CurrentHotkey(kProvider, PadId(id).c_str()).first;
        return code ? keys::KeyName(code) : std::string{};
    }

    ImGuiKey ImKey(const char* id) { return ImOf(keys::CurrentHotkey(kProvider, id).first); }
    ImGuiKey ImPad(const char* id) { return ImOf(keys::CurrentHotkey(kProvider, PadId(id).c_str()).first); }
    bool KeyPressed(const char* id) { return ImFired(keys::CurrentHotkey(kProvider, id), false); }
    bool PadPressed(const char* id) { return ImFired(keys::CurrentHotkey(kProvider, PadId(id).c_str()), false); }
    bool ImPressed(const char* id) { return KeyPressed(id) || PadPressed(id); }
    bool ImReleased(const char* id) {
        return ImFired(keys::CurrentHotkey(kProvider, id), true) || ImFired(keys::CurrentHotkey(kProvider, PadId(id).c_str()), true);
    }

    bool AnyHeld() {
        std::scoped_lock lock(g_idsMutex);
        return std::ranges::any_of(g_ids, [](const std::string& id) {
            const auto held = [](ImGuiKey key) { return key != ImGuiKey_None && ImGui::IsKeyDown(key); };
            return held(ImKey(id.c_str())) || held(ImPad(id.c_str()));
        });
    }

    bool Editors(const char* id) {
        bool capturing = keys::HotkeyEditor(kProvider, id);
        ImGui::SameLine();
        capturing |= keys::HotkeyEditor(kProvider, PadId(id).c_str());
        return capturing;
    }

}
