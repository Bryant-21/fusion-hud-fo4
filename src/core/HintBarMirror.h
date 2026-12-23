#pragma once
// Every redirected menu (bRedirectToButtonBarMenu, the default) hands its BSButtonHintData to
// ButtonBarMenu::SetButtonHintData, whose BSButtonHintBar keeps one BSButtonHint per hint under ButtonHintBarInternal_mc.
#include "fusionui/Abi.h"
#include "hud/ConfigRules.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fusionhud::hintbar {
    inline constexpr std::uint32_t kNoPad = 0xFFFFFFFFu;  // fusionui::common::kNoPad

    struct Rule {
        bool hideStock{}, mirror{};
    };
    // "on": the stock bar is always hidden, and the mirror draws unless a FusionHUD screen draws its own hints.
    // "hints" / "off": ButtonBarMenu is the game's, except under a FusionHUD screen drawing its own hints (two bars showed).
    // Neither bar shows over a message box: ButtonBarMenu's depth is above it, so a tall box's buttons sat under the hints.
    constexpr Rule Decide(config::Elements mode, bool ownHintsOpen, bool messageBox = false) {
        const bool on = mode == config::Elements::On, covered = ownHintsOpen || messageBox;
        return {on || covered, on && !covered};
    }

    // Shared/AS3/BSButtonHint.as getters.
    struct StockHint {
        std::string text;
        std::string pcKey, secondaryPcKey;    // PCKey "(E" / "E)", SecondaryPCKey "(R", empty when none
        std::string controller, secondaryController;  // ControllerButton: a glyph letter on a pad, else the PC key
        bool visible{}, disabled{}, secondaryDisabled{}, flashing{};
    };

    // Made the way the mouse clicks the stock BSButtonHint: its text for the key, its secondary icon for the secondary
    // key.
    struct StockPress {
        int stock = -1;
        bool secondary{};
        [[nodiscard]] const char* Method() const { return secondary ? "onSecondaryButtonClick" : "onTextClick"; }
        bool operator==(const StockPress&) const = default;
    };

    struct Hint {
        std::string key, label;
        std::uint32_t pad = kNoPad;
        bool enabled = true, flashing{};
        int stock = -1;
        int extra = -1;
        bool secondary{};
        bool operator==(const Hint&) const = default;
        [[nodiscard]] StockPress Press() const { return {stock, secondary}; }
    };

    // ControllerButton on a pad is the $Controller_buttons font letter BSButtonHint.NameToTextMap gives the button
    // (Xbox upper case, PlayStation lower case, PS5 Select / Start "}" "|"). Anything else (a PC key "(E", a pair like
    // L2R2, the _Positive / _Negative marks) has no single FusionUI glyph.
    inline std::uint32_t GlyphPad(std::string_view controller) {
        if (controller.size() != 1) return kNoPad;
        static constexpr std::pair<char, std::uint32_t> kGlyphs[]{
            {'A', FUSIONUI_PAD_A}, {'B', FUSIONUI_PAD_B}, {'C', FUSIONUI_PAD_X}, {'D', FUSIONUI_PAD_Y},
            {'E', FUSIONUI_PAD_BACK}, {'F', FUSIONUI_PAD_LS}, {'G', FUSIONUI_PAD_LB}, {'H', FUSIONUI_PAD_LS},
            {'I', FUSIONUI_PAD_LT}, {'K', FUSIONUI_PAD_RS}, {'L', FUSIONUI_PAD_RB}, {'M', FUSIONUI_PAD_RS},
            {'N', FUSIONUI_PAD_RT}, {'O', FUSIONUI_PAD_START}, {'T', FUSIONUI_PAD_DPAD_LEFT}, {'U', FUSIONUI_PAD_DPAD_RIGHT},
            {'V', FUSIONUI_PAD_DPAD_DOWN}, {'W', FUSIONUI_PAD_DPAD_UP}, {'X', FUSIONUI_PAD_RT}, {'Y', FUSIONUI_PAD_LT},
            {'a', FUSIONUI_PAD_A}, {'b', FUSIONUI_PAD_Y}, {'c', FUSIONUI_PAD_X}, {'d', FUSIONUI_PAD_B},
            {'z', FUSIONUI_PAD_BACK}, {'}', FUSIONUI_PAD_BACK}, {'f', FUSIONUI_PAD_LS}, {'g', FUSIONUI_PAD_LB},
            {'i', FUSIONUI_PAD_LS}, {'j', FUSIONUI_PAD_LT}, {'l', FUSIONUI_PAD_RS}, {'m', FUSIONUI_PAD_RB},
            {'n', FUSIONUI_PAD_RS}, {'o', FUSIONUI_PAD_RT}, {'p', FUSIONUI_PAD_START}, {'|', FUSIONUI_PAD_START},
            {'x', FUSIONUI_PAD_RT}, {'y', FUSIONUI_PAD_LT}, {'t', FUSIONUI_PAD_DPAD_LEFT}, {'u', FUSIONUI_PAD_DPAD_RIGHT},
            {'v', FUSIONUI_PAD_DPAD_DOWN}, {'w', FUSIONUI_PAD_DPAD_UP}};
        for (const auto& [glyph, pad] : kGlyphs)
            if (controller[0] == glyph) return pad;
        return kNoPad;
    }

    // The pad button of a hint whose ControllerButton reads as its PC key: the stock movie keeps its keyboard platform under
    // a mixed keyboard / pad input mod (Addictol InputSwitch), yet FusionUI draws pad glyphs once the pad was used last.
    // Enter / Esc are Accept / Cancel everywhere; X and T are MainMenu.as's XButton / YButton, known by their labels.
    inline std::uint32_t KeyPad(std::string_view pcKey, std::string_view text) {
        if (pcKey == "Enter") return FUSIONUI_PAD_A;
        if (pcKey == "Esc") return FUSIONUI_PAD_B;
        if (pcKey == "X" && text == "$DELETE") return FUSIONUI_PAD_X;
        if (pcKey == "T" && (text == "$DELETE" || text == "$DEFAULTS" || text == "$CHANGEUSER" || text == "$SELECT CHARACTER" || text == "$DESKTOP"))
            return FUSIONUI_PAD_Y;
        return kNoPad;
    }

    // BSButtonHintData's gamepad names ("Xenon_A", "Xenon_L2_Alt", "_DPad_Up") -> FUSIONUI_PAD_*; kNoPad otherwise. A
    // chord of two ("Xenon_L1+Xenon_R1") is a fusionui::common::PadChord.
    inline std::uint32_t NamedPad(std::string_view name) {
        if (const auto plus = name.find('+'); plus != std::string_view::npos) {
            const auto first = NamedPad(name.substr(0, plus)), second = NamedPad(name.substr(plus + 1));
            return first == kNoPad || second == kNoPad ? kNoPad : (first + 1) << 8 | second;
        }
        if (name.starts_with("_DPad_")) name.remove_prefix(1);
        else if (name.starts_with("Xenon_")) name.remove_prefix(6);
        if (const auto alt = name.find('_', name.starts_with("DPad_") ? 5 : 0); alt != std::string_view::npos) name = name.substr(0, alt);
        static constexpr std::pair<std::string_view, std::uint32_t> kNames[]{
            {"A", FUSIONUI_PAD_A}, {"B", FUSIONUI_PAD_B}, {"X", FUSIONUI_PAD_X}, {"Y", FUSIONUI_PAD_Y},
            {"LB", FUSIONUI_PAD_LB}, {"L1", FUSIONUI_PAD_LB}, {"RB", FUSIONUI_PAD_RB}, {"R1", FUSIONUI_PAD_RB},
            {"LT", FUSIONUI_PAD_LT}, {"L2", FUSIONUI_PAD_LT}, {"RT", FUSIONUI_PAD_RT}, {"R2", FUSIONUI_PAD_RT},
            {"L3", FUSIONUI_PAD_LS}, {"LS", FUSIONUI_PAD_LS}, {"R3", FUSIONUI_PAD_RS}, {"RS", FUSIONUI_PAD_RS},
            {"Back", FUSIONUI_PAD_BACK}, {"Select", FUSIONUI_PAD_BACK}, {"Start", FUSIONUI_PAD_START},
            {"DPad_Up", FUSIONUI_PAD_DPAD_UP}, {"DPad_Down", FUSIONUI_PAD_DPAD_DOWN}, {"DPad_Left", FUSIONUI_PAD_DPAD_LEFT},
            {"DPad_Right", FUSIONUI_PAD_DPAD_RIGHT}};
        for (const auto& [known, pad] : kNames)
            if (name == known) return pad;
        return kNoPad;
    }
    // Only prefixed names count: a keyboard key "A" or "X" is not a pad button.
    inline std::vector<std::uint32_t> NamedPads(std::string_view key) {
        if (key == "_DPad_LR") return {FUSIONUI_PAD_DPAD_LEFT, FUSIONUI_PAD_DPAD_RIGHT};
        if (key == "_DPad_UD") return {FUSIONUI_PAD_DPAD_UP, FUSIONUI_PAD_DPAD_DOWN};
        std::vector<std::uint32_t> pads;
        while (!key.empty()) {
            const auto split = key.find(" / ");
            const auto part = key.substr(0, split);
            const auto pad = part.starts_with("Xenon_") || part.starts_with("_DPad_") ? NamedPad(part) : kNoPad;
            if (pad == kNoPad) return {};
            pads.push_back(pad);
            key = split == std::string_view::npos ? std::string_view{} : key.substr(split + 3);
        }
        return pads;
    }

    inline std::string BareKey(std::string_view key) {
        if (key.ends_with(')')) key.remove_suffix(1);
        if (key.starts_with('(')) key.remove_prefix(1);
        return std::string(key);
    }

    using Translate = std::function<std::string(std::string_view)>;

    // ButtonText as BSScaleformTranslator::Translate shows it: "$KEY" is one key; "$$KEY rest" translates "$KEY" (up to
    // the first space) and keeps the rest, which is how the STAT page writes "$$Stimpak (3)"; a trailing CR is not part
    // of the key. A key the table lacks shows without its "$" (the engine would show it raw).
    inline std::string Label(std::string_view text, const Translate& translate) {
        if (!text.starts_with('$')) return std::string(text);
        auto key = text;
        std::string_view rest;
        if (text.starts_with("$$")) {
            const auto end = std::find_if(text.begin() + 1, text.end(), [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; });
            const auto split = static_cast<std::size_t>(end - text.begin());
            key = text.substr(1, split - 1);
            rest = text.substr(split);
        } else if (text.ends_with('\r')) {
            key.remove_suffix(1);
        }
        auto label = key.size() > 1 ? translate(key) : std::string();
        if (label.empty() || label == key) label = std::string(key.substr(1));
        return label.append(rest);
    }

    // On the keyboard platform ControllerButton is the PC key, whose single letters ("X", "T") are also glyph letters.
    inline std::uint32_t Pad(const StockHint& hint) {
        const auto pad = hint.controller == hint.pcKey ? kNoPad : GlyphPad(hint.controller);
        return pad == kNoPad ? KeyPad(BareKey(hint.pcKey), hint.text) : pad;
    }

    // A confirm box lists the bar's hints top-down with the first selected, so the cancel goes last: the main menu's load
    // confirm keeps CANCEL before CONFIRM in its bar.
    inline std::vector<std::size_t> ConfirmOrder(const std::vector<StockHint>& stock) {
        std::vector<std::size_t> order(stock.size());
        for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
        std::ranges::stable_partition(order, [&](std::size_t i) { return Pad(stock[i]) != FUSIONUI_PAD_B && stock[i].text != "$CANCEL"; });
        return order;
    }

    inline std::vector<Hint> Mirror(const std::vector<StockHint>& stock, const Translate& translate) {
        std::vector<Hint> out;
        for (std::size_t i = 0; i < stock.size(); ++i) {
            const auto& hint = stock[i];
            if (!hint.visible || hint.text.empty()) continue;
            auto label = Label(hint.text, translate);
            if (label.empty()) label = hint.text;
            out.push_back({BareKey(hint.pcKey), std::move(label), Pad(hint), !hint.disabled, hint.flashing, static_cast<int>(i)});
            if (!hint.secondaryController.empty())
                out.push_back({BareKey(hint.secondaryPcKey), {}, GlyphPad(hint.secondaryController), !hint.secondaryDisabled, false,
                               static_cast<int>(i), -1, true});
        }
        return out;
    }

    // `index` is the owner's press index.
    struct ExtraHint {
        std::string key, label;
        std::uint32_t pad = kNoPad;
        bool enabled = true;
        int index{};
    };

    inline std::vector<Hint> Merge(std::vector<Hint> hints, const std::vector<ExtraHint>& extra) {
        for (const auto& hint : extra)
            if (!hint.label.empty()) hints.push_back({hint.key, hint.label, hint.pad, hint.enabled, false, -1, hint.index});
        return hints;
    }
}
