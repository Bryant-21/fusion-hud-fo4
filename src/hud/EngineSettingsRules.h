#pragma once
#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "hud/UiText.h"

namespace fusionhud::enginesettings {
    enum class Control { Stepper = 1, Checkbox = 2 };  // the stock OptionsList movieType
    enum class Category { None = -1, Gameplay = 0, Display = 2 };  // the stock SettingsList_mc row; None: MOD SETTINGS only

    struct Write {
        std::string_view setting;  // "name:Section"
        std::string value;
    };
    struct Choice {
        std::string label;
        std::vector<Write> writes;
    };
    struct Definition {
        std::string_view label;
        Control control;
        Category category;
        std::vector<Choice> choices;  // a checkbox has exactly [off, on]; every choice writes the same settings
        std::string_view help{};
    };
    // FusionHUD.toml's, unlike every other row's: its default replaces the game's bPipboyDisableFX without touching the ini.
    inline constexpr std::string_view kNoPipboyEffects = "bDisableScreenEffects:QuickBoy";
    // FusionHUD.toml's too: the game has no ini setting for the field of view it draws the gun and hands with. 0 = the view's.
    inline constexpr std::string_view kGunFov = "fGunFOV:Camera";
    using Reader = std::function<std::optional<std::string>(std::string_view)>;
    struct Name {
        std::string_view key, section;
    };

    inline std::optional<Name> SplitName(std::string_view setting) {
        const auto colon = setting.find(':');
        if (colon == std::string_view::npos || colon == 0 || colon + 1 == setting.size()) return std::nullopt;
        return Name{setting.substr(0, colon), setting.substr(colon + 1)};
    }

    // The stock category whose row text ("$DISPLAY") this is; our rows go only under these.
    inline std::optional<Category> CategoryOf(std::string_view stockText) {
        if (stockText == "$GAMEPLAY") return Category::Gameplay;
        if (stockText == "$DISPLAY") return Category::Display;
        return std::nullopt;
    }

    namespace detail {
        inline std::string Format(const char* pattern, double value) {
            char text[32];
            std::snprintf(text, sizeof text, pattern, value);
            return text;
        }
        inline std::optional<double> Number(std::string_view text) {
            double value{};
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
            return error == std::errc{} && end == text.data() + text.size() ? std::optional(value) : std::nullopt;
        }
        inline bool Same(std::string_view a, std::string_view b) {
            return a.size() == b.size() && std::ranges::equal(a, b, [](char x, char y) {
                       return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
                   });
        }
        inline Choice FovChoice(std::string_view setting, double degrees) {
            return {Format(degrees == std::floor(degrees) ? "%.0f" : "%.1f", degrees), {{setting, Format("%.4f", degrees)}}};
        }
        inline Definition Fov(std::string_view label, std::string_view setting) {
            Definition definition{label, Control::Stepper, Category::Display, {}};
            for (int degrees = 60; degrees <= 130; degrees += 5) definition.choices.push_back(FovChoice(setting, degrees));
            return definition;
        }
        inline Definition GunFov() {
            auto definition = Fov("Gun and Hands Field of View", kGunFov);
            definition.choices.insert(definition.choices.begin(), {"Same as First Person", {{kGunFov, "0.0000"}}});
            return definition;
        }
        inline Definition Toggle(std::string_view label, std::string_view setting, Category category = Category::Display) {
            return {label, Control::Checkbox, category, {{"OFF", {{setting, "0"}}}, {"ON", {{setting, "1"}}}}};
        }
        inline Definition Steps(std::string_view label, std::vector<std::string_view> settings,
                                std::vector<std::pair<std::string, std::vector<std::string>>> choices, Category category = Category::Display) {
            Definition definition{label, Control::Stepper, category, {}};
            for (auto& [name, values] : choices) {
                Choice choice{name, {}};
                for (std::size_t i = 0; i < settings.size(); ++i) choice.writes.push_back({settings[i], values[i]});
                definition.choices.push_back(std::move(choice));
            }
            return definition;
        }
    }

    // "(Restart)" rows size engine resources at startup; the rest change the
    // running setting at once (only the two fields of view are known to redraw live).
    inline const std::vector<Definition>& Catalog() {
        using namespace detail;
        static const std::vector<Definition> catalog{
            Steps("Window Mode (Restart)", {"bFull Screen:Display", "bBorderless:Display"},
                  {{"Fullscreen", {"1", "0"}}, {"Borderless", {"0", "1"}}, {"Windowed", {"0", "0"}}}),
            Steps("Resolution (Restart)", {"iSize W:Display", "iSize H:Display"},
                  {{"1280 x 720", {"1280", "720"}}, {"1366 x 768", {"1366", "768"}}, {"1600 x 900", {"1600", "900"}},
                   {"1920 x 1080", {"1920", "1080"}}, {"1920 x 1200", {"1920", "1200"}}, {"2560 x 1080", {"2560", "1080"}},
                   {"2560 x 1440", {"2560", "1440"}}, {"2560 x 1600", {"2560", "1600"}}, {"3440 x 1440", {"3440", "1440"}},
                   {"3840 x 2160", {"3840", "2160"}}}),
            Toggle("VSync (Restart)", "iPresentInterval:Display"),
            Steps("Texture Quality (Restart)", {"iTexMipMapSkip:Display"}, {{"Low", {"2"}}, {"Medium", {"1"}}, {"High", {"0"}}}),
            Steps("Water Quality (Restart)", {"bUseWaterReflections:Water", "bUseWaterDisplacements:Water"},
                  {{"Low", {"0", "0"}}, {"Medium", {"1", "0"}}, {"High", {"1", "1"}}}),
            Steps("God Rays", {"bVolumetricLightingEnable:Display", "iVolumetricLightingQuality:Display"},
                  {{"Off", {"0", "0"}}, {"Low", {"1", "0"}}, {"Medium", {"1", "1"}}, {"High", {"1", "2"}}, {"Ultra", {"1", "3"}}}),
            Steps("Shadow Quality (Restart)", {"iShadowMapResolution:Display"}, {{"Low", {"1024"}}, {"Medium", {"2048"}}, {"High", {"4096"}}}),
            Steps("Shadow Distance", {"fShadowDistance:Display", "fDirShadowDistance:Display"},
                  {{"Low", {"3000.0000", "3000.0000"}}, {"Medium", {"10000.0000", "10000.0000"}},
                   {"High", {"14000.0000", "14000.0000"}}, {"Ultra", {"20000.0000", "20000.0000"}}}),
            Toggle("Depth of Field", "bDoDepthOfField:ImageSpace"),
            // FirstPersonState::Update sets the whole view to fDefault1stPersonFOV; fDefaultWorldFOV is the third-person view's.
            Fov("Third-Person Field of View", "fDefaultWorldFOV:Display"),
            Fov("First-Person Field of View", "fDefault1stPersonFOV:Display"),
            GunFov(),
            Toggle("Motion Blur", "bMBEnable:ImageSpace"),
            Toggle("Lens Flare", "bLensFlare:ImageSpace"),
            Toggle("Ambient Occlusion", "bSAOEnable:Display"),
            Steps("Anti-Aliasing (Restart)", {"sAntiAliasing:Display"}, {{"Off", {""}}, {"FXAA", {"FXAA"}}, {"TAA", {"TAA"}}}),
            Steps("Anisotropic Filtering (Restart)", {"iMaxAnisotropy:Display"},
                  {{"Off", {"0"}}, {"2x", {"2"}}, {"4x", {"4"}}, {"8x", {"8"}}, {"16x", {"16"}}}),
            Steps("Decal Quality (Restart)", {"uMaxDecals:Decals", "uMaxSkinDecals:Decals"},
                  {{"Low", {"100", "25"}}, {"Medium", {"250", "50"}}, {"High", {"500", "75"}}, {"Ultra", {"1000", "100"}}}),
            Steps("Grass Density (Restart)", {"iMinGrassSize:Grass"}, {{"Low", {"80"}}, {"Medium", {"60"}}, {"High", {"40"}}, {"Ultra", {"20"}}}),
            Toggle("Screen Space Reflections", "bScreenSpaceReflections:LightingShader"),
            Toggle("Wetness", "bEnableWetnessMaterials:Display"),
            Toggle("Rain Occlusion", "bPrecipitationOcclusion:Display"),
            {"Pip-Boy Screen Effects", Control::Checkbox, Category::Display,
             {{"OFF", {{kNoPipboyEffects, "1"}}}, {"ON", {{kNoPipboyEffects, "0"}}}},
             "The screen distortion, flicker and scanlines (FX) when using the Pip-Boy."},
            // FO4's stock slider is X; its Y scale ships at 0.021 like X.
            Steps("Vertical Look Sensitivity", {"fMouseHeadingYScale:Controls"},
                  {{"50%", {"0.0105"}}, {"75%", {"0.0158"}}, {"100%", {"0.0210"}}, {"125%", {"0.0263"}}, {"150%", {"0.0315"}},
                   {"200%", {"0.0420"}}},
                  Category::Gameplay),
            Toggle("Compass", "bShowCompass:Interface", Category::None),
            Toggle("Crosshair", "bCrosshairEnabled:MAIN", Category::None),
            Toggle("World Markers", "bShowFloatingQuestMarkers:GamePlay", Category::None),
        };
        return catalog;
    }

    inline std::vector<const Definition*> RowsFor(Category category) {
        std::vector<const Definition*> rows;
        for (const auto& definition : Catalog())
            if (definition.category == category) rows.push_back(&definition);
        return rows;
    }

    inline bool Matches(const Definition& definition, const Write& write, const Reader& read) {
        const auto current = read(write.setting);
        if (!current) return false;
        const auto have = detail::Number(*current), want = detail::Number(write.value);
        if (!have || !want) return detail::Same(*current, write.value);
        return definition.control == Control::Checkbox ? (*have != 0) == (*want != 0) : std::abs(*have - *want) < 0.0001 + std::abs(*want) * 1e-4;
    }

    inline std::size_t Selected(const Definition& definition, const Reader& read) {
        for (std::size_t i = 0; i < definition.choices.size(); ++i)
            if (std::ranges::all_of(definition.choices[i].writes, [&](const Write& write) { return Matches(definition, write, read); })) return i;
        return 0;
    }

    inline Definition WithCurrent(const Definition& definition, const Reader& read) {
        if (definition.control != Control::Stepper) return definition;
        const auto matches = [&](const Choice& choice) {
            return std::ranges::all_of(choice.writes, [&](const Write& write) { return Matches(definition, write, read); });
        };
        if (std::ranges::any_of(definition.choices, matches)) return definition;
        Choice custom{"Custom", {}};
        for (const auto& write : definition.choices.front().writes) {
            const auto current = read(write.setting);
            if (!current) return definition;
            custom.writes.push_back({write.setting, *current});
        }
        auto result = definition;
        if (definition.label.find("Field of View") == std::string_view::npos) {
            result.choices.push_back(std::move(custom));
            return result;
        }
        const auto degrees = detail::Number(custom.writes.front().value);
        if (!degrees || *degrees < 1 || *degrees > 179) return definition;
        const auto value = std::round(*degrees * 10) / 10;
        const auto at = std::ranges::find_if(result.choices, [&](const Choice& choice) { return *detail::Number(choice.writes.front().value) > value; });
        result.choices.insert(at, detail::FovChoice(custom.writes.front().setting, value));
        return result;
    }

    // The engine's interface colours, edited with colour pickers on the HUD page. An i* setting holds 0-255, an f* one 0-1.
    // The HUD and power armor HUD redraw at once; the Pip-Boy and mod menus read theirs when they next open.
    struct ColorTarget {
        std::string_view label;
        std::array<std::string_view, 3> settings;
        std::array<float, 3> fallback;
    };
    inline constexpr std::array kColors{
        ColorTarget{"HUD", {"iHUDColorR:Interface", "iHUDColorG:Interface", "iHUDColorB:Interface"}, {18 / 255.0F, 1.0F, 21 / 255.0F}},
        ColorTarget{"Pip-Boy", {"fPipboyEffectColorR:Pipboy", "fPipboyEffectColorG:Pipboy", "fPipboyEffectColorB:Pipboy"},
                    {0.1019608F, 0.5019608F, 1.0F}},
        ColorTarget{"Power Armor HUD", {"fPAEffectColorR:Pipboy", "fPAEffectColorG:Pipboy", "fPAEffectColorB:Pipboy"},
                    {0.4823529F, 0.6666667F, 0.8509804F}},
        ColorTarget{"Workbench Mod Menu", {"fModMenuEffectColorR:VATS", "fModMenuEffectColorG:VATS", "fModMenuEffectColorB:VATS"},
                    {0.49F, 0.99F, 0.42F}},
        ColorTarget{"Workbench Mod Highlight",
                    {"fModMenuEffectHighlightColorR:VATS", "fModMenuEffectHighlightColorG:VATS", "fModMenuEffectHighlightColorB:VATS"},
                    {0.0706F, 1.0F, 0.0824F}},
        ColorTarget{"Power Armor Mod Menu", {"fModMenuEffectPAColorR:VATS", "fModMenuEffectPAColorG:VATS", "fModMenuEffectPAColorB:VATS"},
                    {1.0F, 0.82F, 0.41F}},
        ColorTarget{"Power Armor Mod Highlight",
                    {"fModMenuEffectHighlightPAColorR:VATS", "fModMenuEffectHighlightPAColorG:VATS", "fModMenuEffectHighlightPAColorB:VATS"},
                    {1.0F, 0.82F, 0.41F}},
    };

    inline Choice ColorChoice(const ColorTarget& target, const std::array<float, 3>& rgb) {
        Choice choice{std::string(target.label) + " color", {}};
        for (std::size_t i = 0; i < rgb.size(); ++i) {
            const auto value = std::clamp(rgb[i], 0.0F, 1.0F);
            choice.writes.push_back({target.settings[i], target.settings[i].starts_with('i') ? std::to_string(std::lround(value * 255.0F))
                                                                                              : detail::Format("%.4f", value)});
        }
        return choice;
    }

    inline std::optional<std::array<float, 3>> ColorOf(const ColorTarget& target, const Reader& read) {
        std::array<float, 3> rgb{};
        for (std::size_t i = 0; i < rgb.size(); ++i) {
            const auto text = read(target.settings[i]);
            const auto value = text ? detail::Number(*text) : std::nullopt;
            if (!value) return std::nullopt;
            rgb[i] = static_cast<float>(target.settings[i].starts_with('i') ? *value / 255.0 : *value);
        }
        return rgb;
    }

    inline std::string Shown(std::string_view english) {
        if (english == "Window Mode (Restart)") return fusionhud::i18n::Text("$FusionHUD_EngWindowModeRestart", "Window Mode (Restart)");
        if (english == "Resolution (Restart)") return fusionhud::i18n::Text("$FusionHUD_EngResolutionRestart", "Resolution (Restart)");
        if (english == "VSync (Restart)") return fusionhud::i18n::Text("$FusionHUD_EngVSyncRestart", "VSync (Restart)");
        if (english == "Texture Quality (Restart)") return fusionhud::i18n::Text("$FusionHUD_EngTextureQualityRestart", "Texture Quality (Restart)");
        if (english == "Water Quality (Restart)") return fusionhud::i18n::Text("$FusionHUD_EngWaterQualityRestart", "Water Quality (Restart)");
        if (english == "God Rays") return fusionhud::i18n::Text("$FusionHUD_EngGodRays", "God Rays");
        if (english == "Shadow Quality (Restart)") return fusionhud::i18n::Text("$FusionHUD_EngShadowQualityRestart", "Shadow Quality (Restart)");
        if (english == "Shadow Distance") return fusionhud::i18n::Text("$Shadow Distance", "Shadow Distance");
        if (english == "Depth of Field") return fusionhud::i18n::Text("$FusionHUD_EngDepthOfField", "Depth of Field");
        if (english == "Third-Person Field of View") return fusionhud::i18n::Text("$FusionHUD_EngThirdPersonFieldOfView", "Third-Person Field of View");
        if (english == "Gun and Hands Field of View") return fusionhud::i18n::Text("$FusionHUD_EngGunFieldOfView", "Gun and Hands Field of View");
        if (english == "Same as First Person") return fusionhud::i18n::Text("$FusionHUD_EngSameAsFirstPerson", "Same as First Person");
        if (english == "First-Person Field of View") return fusionhud::i18n::Text("$FusionHUD_EngFirstPersonFieldOfView", "First-Person Field of View");
        if (english == "Motion Blur") return fusionhud::i18n::Text("$FusionHUD_EngMotionBlur", "Motion Blur");
        if (english == "Lens Flare") return fusionhud::i18n::Text("$FusionHUD_EngLensFlare", "Lens Flare");
        if (english == "Ambient Occlusion") return fusionhud::i18n::Text("$FusionHUD_EngAmbientOcclusion", "Ambient Occlusion");
        if (english == "Anti-Aliasing (Restart)") return fusionhud::i18n::Text("$FusionHUD_EngAntiAliasingRestart", "Anti-Aliasing (Restart)");
        if (english == "Anisotropic Filtering (Restart)") return fusionhud::i18n::Text("$FusionHUD_EngAnisotropicFilteringRestart", "Anisotropic Filtering (Restart)");
        if (english == "Decal Quality (Restart)") return fusionhud::i18n::Text("$FusionHUD_EngDecalQualityRestart", "Decal Quality (Restart)");
        if (english == "Grass Density (Restart)") return fusionhud::i18n::Text("$FusionHUD_EngGrassDensityRestart", "Grass Density (Restart)");
        if (english == "Screen Space Reflections") return fusionhud::i18n::Text("$FusionHUD_EngScreenSpaceReflections", "Screen Space Reflections");
        if (english == "Wetness") return fusionhud::i18n::Text("$FusionHUD_EngWetness", "Wetness");
        if (english == "Rain Occlusion") return fusionhud::i18n::Text("$FusionHUD_EngRainOcclusion", "Rain Occlusion");
        if (english == "Pip-Boy Screen Effects") return fusionhud::i18n::Text("$FusionHUD_EngPipBoyScreenEffects", "Pip-Boy Screen Effects");
        if (english == "Vertical Look Sensitivity") return fusionhud::i18n::Text("$FusionHUD_EngVerticalLookSensitivity", "Vertical Look Sensitivity");
        if (english == "Fullscreen") return fusionhud::i18n::Text("$FusionHUD_EngFullscreen", "Fullscreen");
        if (english == "Borderless") return fusionhud::i18n::Text("$FusionHUD_EngBorderless", "Borderless");
        if (english == "Windowed") return fusionhud::i18n::Text("$FusionHUD_EngWindowed", "Windowed");
        if (english == "Low") return fusionhud::i18n::Text("$FusionHUD_EngLow", "Low");
        if (english == "Medium") return fusionhud::i18n::Text("$FusionHUD_EngMedium", "Medium");
        if (english == "High") return fusionhud::i18n::Text("$FusionHUD_EngHigh", "High");
        if (english == "Ultra") return fusionhud::i18n::Text("$FusionHUD_EngUltra", "Ultra");
        if (english == "Off") return fusionhud::i18n::Text("$FusionHUD_EngOff", "Off");
        if (english == "Custom") return fusionhud::i18n::Text("$FusionHUD_EngCustom", "Custom");
        if (english == "The screen distortion, flicker and scanlines (FX) when using the Pip-Boy.") return fusionhud::i18n::Text("$FusionHUD_EngPipboyFxHelp", "The screen distortion, flicker and scanlines (FX) when using the Pip-Boy.");
        if (english == "HUD") return fusionhud::i18n::Text("$HUD", "HUD");
        if (english == "Pip-Boy") return fusionhud::i18n::Text("$FusionHUD_PipBoy", "Pip-Boy");
        if (english == "Power Armor HUD") return fusionhud::i18n::Text("$FusionHUD_EngPowerArmorHUD", "Power Armor HUD");
        if (english == "Workbench Mod Menu") return fusionhud::i18n::Text("$FusionHUD_EngWorkbenchModMenu", "Workbench Mod Menu");
        if (english == "Workbench Mod Highlight") return fusionhud::i18n::Text("$FusionHUD_EngWorkbenchModHighlight", "Workbench Mod Highlight");
        if (english == "Power Armor Mod Menu") return fusionhud::i18n::Text("$FusionHUD_EngPowerArmorModMenu", "Power Armor Mod Menu");
        if (english == "Power Armor Mod Highlight") return fusionhud::i18n::Text("$FusionHUD_EngPowerArmorModHighlight", "Power Armor Mod Highlight");
        if (english == "OFF") return fusionhud::i18n::Text("$OFF", "OFF");
        if (english == "ON") return fusionhud::i18n::Text("$ON", "ON");
        return std::string(english);
    }

    inline std::optional<std::size_t> ChoiceOf(const Definition& definition, double value) {
        if (!std::isfinite(value) || value < 0 || value != std::floor(value) || value >= static_cast<double>(definition.choices.size()))
            return std::nullopt;
        return static_cast<std::size_t>(value);
    }
}
