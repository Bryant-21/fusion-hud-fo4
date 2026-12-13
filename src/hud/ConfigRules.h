#pragma once
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "hud/UiText.h"

namespace fusionhud::config {
    // Color rows store 0-255 channels in `<key>R`, `<key>G` and `<key>B`; their fallback is RRGGBB hex.
    // ColorSet rows store a file stem from FusionHUD/ColorSets, listed in game (text to BACUP).
    // Link rows point at a setting whose home is another page: `section` / `key` name that home row.
    // Highlight rows store "auto" or RRGGBB hex; drawn with the interface colour pickers, beside the HUD colour (text to BACUP).
    // IconSource rows store "auto" or an installed icon library's file name, listed in game (text to BACUP).
    enum class Kind { Toggle, Choice, Int, Float, Key, Text, Action, Color, ColorSet, Link, Highlight, IconSource };
    enum class Applies { Live, NextUse, Restart };

    // Written as a Text call with literal key and English so `modkit mod translate-ui` collects it; plain English has no key.
    struct Words {
        std::string_view key;
        std::string_view english;
        constexpr Words() = default;
        constexpr Words(const char* text) : english(text) {}
        constexpr Words(std::string_view key, std::string_view english) : key(key), english(english) {}
        constexpr operator std::string_view() const { return english; }
        constexpr bool empty() const { return english.empty(); }
        constexpr bool operator==(std::string_view other) const { return english == other; }
        std::string Shown() const { return key.empty() ? std::string(english) : fusionhud::i18n::Text(key, english); }
    };
    constexpr Words Text(std::string_view key, std::string_view english) { return {key, english}; }

    struct Choice {
        std::string_view value;
        Words label;
    };

    // Action rows run `key` as a command instead of editing the config.
    struct Setting {
        std::string_view section;
        std::string_view key;
        Words label;
        Words help;
        Kind kind{};
        std::string_view fallback;
        double min{};
        double max{};
        double step{};
        std::span<const Choice> choices{};
        Applies applies{Applies::Live};
        // "key=value" in the same section, written whenever this row changes (a picker choosing its own mode).
        std::string_view selects{};
        // Key rows: the binding takes Shift / Ctrl / Alt ("<virtual key>,<modifiers>", pipboy/core/Keys.h) and is edited on
        // the page; other key rows show their "<virtual key>,0" read-only.
        bool modifiers{};
    };

    struct Group {
        Words title;
        std::span<const Setting> settings;
        // Its rows are gated by another switch (named in the title), so they stay live with the page's feature off.
        bool independent{};
    };

    struct Category {
        std::string_view id;
        Words title;
        std::string_view icon;  // Font Awesome 6 Solid, UTF-8
        std::span<const std::string_view> engineRows{};
        bool engineColors{};
    };

    // Every TOML key has exactly one home: Globals() ([General]) or one feature's masters / groups. A feature with no
    // masters has no switch and is always on.
    struct Feature {
        std::string_view id;
        std::string_view section;
        Words name;
        Words summary;
        std::string_view category;
        std::span<const Setting> masters;
        std::span<const Group> groups;
        std::span<const std::string_view> engineRows{};
        std::string_view gameSwitch{};  // the enginesettings toggle that hides FO4's own, and so this feature
        // A toggle in `section`, alone in its group, that hands the feature back to FO4: its page shows that row first and
        // nothing else while it is on.
        std::string_view standDown{};
    };

    std::span<const Category> Categories();
    std::span<const Setting> Globals();
    std::span<const Feature> Features();
    const Setting* Find(std::string_view section, std::string_view key);
    const Feature* HomeOf(std::string_view section, std::string_view key);
    // Extra words the settings search matches for a feature id, a row's "section/key" or a game setting's label.
    std::string_view SearchWords(std::string_view id);

    // [General] sElements: "on" draws every feature as set. "hints" stands every element down (each toggle reads as
    // HintsOnlyOverrides() says) except the Pip-Boy hotkey hint bar, for players whose HUD and Pip-Boy come from another
    // mod (FallUI). "off" also turns every feature's master off and hides that hint bar: the game is stock, with the plugin
    // loaded so MOD SETTINGS can turn it back on. The toggles themselves stay as set.
    // "hud" leaves every menu and the Pip-Boy to Fallout 4 and draws the HUD as set.
    enum class Elements { On, Off, Hints, Hud };
    Elements ParseElements(std::string_view value);  // anything unknown is On
    struct Override {
        std::string_view section;
        std::string_view key;
        bool value;
        std::string_view choice{};  // a Choice row's forced value; `value` is unused
    };
    std::span<const Override> HintsOnlyOverrides();
    // [General] bFallout76Only: what Fallout 76 does not show reads off.
    std::span<const Override> Fallout76OnlyOverrides();
    // [Workbench] bUseOriginalMenus: every toggle that changes a workbench menu reads off (settings::Effective()).
    std::span<const Override> OriginalWorkbenchOverrides();
    std::vector<Override> OverridesFor(Elements mode);

    struct Presets {
        Elements elements{};
        bool fallout76Only{};
        template <class Document>
        static Presets From(const Document& document) {
            return {ParseElements(document.GetString("General", "sElements", "on")), document.GetBool("General", "bFallout76Only", false)};
        }
    };
    enum class ForcedBy { Elements, Fallout76Only };
    struct Forced {
        Override to;
        ForcedBy by{};
    };
    // The preset that decides this key, sElements first.
    std::optional<Forced> ForcedValue(Presets presets, std::string_view section, std::string_view key);
    std::string PresetName(Presets presets, ForcedBy by);
    std::string DisplayLabel(const Setting& row, Presets presets);

    template <class Document>
    void ApplyPresets(Document& document) {
        const auto presets = Presets::From(document);
        const auto apply = [&](const Override& row) {
            const std::string section(row.section), key(row.key);
            if (row.choice.empty()) document.Set(section, key, row.value);
            else document.Set(section, key, std::string(row.choice));
        };
        if (presets.fallout76Only)
            for (const auto& row : Fallout76OnlyOverrides()) apply(row);
        for (const auto& row : OverridesFor(presets.elements)) apply(row);
    }
}
