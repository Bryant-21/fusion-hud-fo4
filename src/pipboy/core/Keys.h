#pragma once
#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>

namespace fusionhud::pipboy::keys {
    inline int ParseKey(std::string_view value) {
        const auto comma = value.find(',');
        const auto number = value.substr(0, comma);
        int key{};
        const auto [end, error] = std::from_chars(number.data(), number.data() + number.size(), key);
        if (error != std::errc{} || end != number.data() + number.size() || key < 0 || key > 255 ||
            (comma != std::string_view::npos && value.substr(comma + 1) != "0"))
            return 0;
        return key;
    }

    // "<virtual key>,<modifiers>" for the bindings that take modifiers: Shift 1, Ctrl 2, Alt 4 (fusionui::keys::Binding).
    struct Chord {
        int vk{}, modifiers{};
        bool operator==(const Chord&) const = default;
    };

    inline Chord ParseChord(std::string_view value) {
        const auto comma = value.find(',');
        const auto number = [](std::string_view text, int max) {
            int out{};
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), out);
            return error == std::errc{} && end == text.data() + text.size() && out >= 0 && out <= max ? out : -1;
        };
        const int vk = number(value.substr(0, comma), 255);
        const int modifiers = comma == std::string_view::npos ? 0 : number(value.substr(comma + 1), 7);
        return vk < 0 || modifiers < 0 ? Chord{} : Chord{vk, modifiers};
    }

    // A key the player set in FusionHUD.toml before it moved to the Keybindings page: "0,0" keeps it unbound, an
    // unreadable value takes `fallback`.
    inline Chord CarriedChord(std::string_view value, std::string_view fallback) {
        const auto chord = ParseChord(value);
        return chord.vk || value == "0" || value.starts_with("0,") ? chord : ParseChord(fallback);
    }

    inline std::string FormatChord(Chord chord) { return std::to_string(chord.vk) + "," + std::to_string(chord.modifiers); }

    // Exactly the bound modifiers are held, so N and Shift+N are two bindings.
    constexpr bool Fires(Chord chord, int vk, int heldModifiers) { return chord.vk && chord.vk == vk && chord.modifiers == heldModifiers; }

    inline std::string ChordText(Chord chord, std::string_view key) {
        std::string text;
        if (chord.modifiers & 2) text += "Ctrl+";
        if (chord.modifiers & 1) text += "Shift+";
        if (chord.modifiers & 4) text += "Alt+";
        return text.append(key);
    }

    // Whether the Pip-Boy bar answers a hint: STAT hints (FUSIONHUD_HOTKEY_STAT) need their page on top of the focus.
    constexpr bool Answers(bool statHint, bool focused, bool statPage) { return focused && (statPage || !statHint); }
}
