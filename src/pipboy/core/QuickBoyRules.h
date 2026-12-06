#pragma once

#include "fusionframework/Config.h"
#include "pipboy/core/Keys.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace fusionhud::pipboy::quickboy {
constexpr float kMinScale = 0.75F, kMaxScale = 1.5F;
// The flat view's Interface3D renderer, which the Pip-Boy menus (and the CursorMenu over them) draw into.
constexpr auto kFlatRenderer = "FusionHUDQuickBoy";

// A Pip-Boy terminal takes the wrist renderer's name as it opens (TerminalMenu::InitMenu blanks the PipboyMenu's), and the
// PipboyMenu takes the name back when the terminal closes; Interface3D draws a menu only into the renderer it names.
inline bool MovesToFlatView(bool quick, std::string_view renderer)
{
    return quick && renderer == "PipboyMenu";
}

struct ScreenTransform { float x, y, z, scale; };

// GFx Event/MouseEvent layout from the FO4 PDB (UDTs 1c8d5/1c8df).
struct MouseEvent {
    std::uint32_t type, modifiers;
    float x, y, wheel;
    std::uint32_t button, index;
};
static_assert(sizeof(MouseEvent) == 28);

// Project76 QuickboyGeometry uses the PA translation and subtracts 50 from Z.
inline ScreenTransform ScreenPlacement(float aspect, float scale = 1.0F)
{
    const auto matchesAspect = [aspect](float target) { return aspect > target - 0.0001F && aspect < target + 0.0001F; };
    return {matchesAspect(16.0F / 9.0F) || matchesAspect(16.0F / 10.0F) ? 0.0F : -38.5F,
            350.0F, -50.0F, std::clamp(scale, kMinScale, kMaxScale)};
}

// Values keep Project76's iUseCustomColor meaning (0 Pip-Boy color, 1 custom); any other value is Own.
enum class ColorMode { Pipboy = 0, Own = 1, HUD = 2 };
inline ColorMode ColorModeFrom(int value)
{
    return value == 0 ? ColorMode::Pipboy : value == 2 ? ColorMode::HUD : ColorMode::Own;
}

// The menu tint is a Scaleform color multiplier (color x brightness per channel), and each channel clips at 1:
// brightening past the color's brightest channel turns white text white, not the color.
inline float TintBrightness(std::uint32_t color, float brightness)
{
    const auto peak = std::max({color >> 16 & 0xFF, color >> 8 & 0xFF, color & 0xFF});
    return peak ? std::min(brightness, 255.0F / static_cast<float>(peak)) : brightness;
}

struct Settings {
    bool enabled{true};
    bool preferred{};
    int key{122};
    bool controller{true};
    ColorMode colorMode{ColorMode::Pipboy};
    std::uint32_t color{0xFFB542};
    float scale{1.0F};
    float brightness{1.0F};

    static Settings FromConfig(const fusionframework::config::Document& ini)
    {
        const auto channel = [&](const char* key, int fallback) {
            return static_cast<std::uint32_t>(std::clamp(ini.GetInt("QuickBoy", key, fallback), std::int64_t{0}, std::int64_t{255}));
        };
        const auto finite = [&](const char* key, double fallback) {
            const auto value = ini.GetFloat("QuickBoy", key, fallback);
            return static_cast<float>(std::isfinite(value) ? value : fallback);
        };
        return {ini.GetBool("QuickBoy", "bEnabled", true), ini.GetBool("QuickBoy", "bOpenInQuickBoy", true),
                keys::ParseKey(ini.GetString("QuickBoy", "sViewKey", "122,0")),
                ini.GetBool("QuickBoy", "bPadSwitchesView", true),
                ColorModeFrom(static_cast<int>(ini.GetInt("QuickBoy", "iColorMode", 0))),
                channel("iColorR", 255) << 16 | channel("iColorG", 181) << 8 | channel("iColorB", 66),
                std::clamp(finite("fScale", 1.0), kMinScale, kMaxScale),
                std::clamp(finite("fBrightness", 1.0), 0.5F, 3.0F)};
    }
};

inline bool CanOpen(const Settings& settings, bool movie, bool renderer, bool otherProvider,
                    std::string_view menu)
{
    return settings.enabled && settings.preferred && movie && renderer && !otherProvider && menu == "PipboyMenu";
}

inline bool ToggleButton(const Settings& settings, bool gamepad, int code)
{
    return gamepad ? settings.controller && code == 0x10020 : settings.key != 0 && code == settings.key;
}

// Esc in the Pip-Boy. FO4 maps Esc only to "Pause" (Main Gameplay; Menu Mode's Cancel is Tab alone), and
// MenuOpenHandler opens the pause menu on its release before the menu stack sees it, so the Pip-Boy never closes on
// it. A press and its release, both while the Pip-Boy has focus, close it as Tab does; that key's edges and repeats
// stay from MenuOpenHandler.
struct EscapeKey {
    enum class Act { Pass, Swallow, Close };
    bool armed{};

    Act On(bool focused, bool pressed, bool released)
    {
        if (!focused) { armed = false; return Act::Pass; }
        if (pressed) armed = true;
        if (!armed) return Act::Pass;
        if (!released) return Act::Swallow;
        armed = false;
        return Act::Close;
    }
};

// The wrist and power armor screens take their color from FO4's Pip-Boy screen pass (ImageSpaceEffectPipboyScreen:
// fPipboyEffectColor, fPAEffectColor in power armor). bPipboyDisableFX swaps that pass for a plain copy, so the menu
// then carries the color itself; with the pass on, a menu tint would apply the color twice.
enum class ArmTint { None, Pipboy, PowerArmor };
inline ArmTint ArmTintFor(bool fxDisabled, bool powerArmor)
{
    return !fxDisabled ? ArmTint::None : powerArmor ? ArmTint::PowerArmor : ArmTint::Pipboy;
}

// DrawWorld draws the first-person arms whenever their root is not culled, and only FO4's first-person camera state
// shows them (Show1stPerson). Arms Quick-Boy hid go back only into a first-person view.
inline bool ShowViewModelAgain(bool hiddenByQuickBoy, bool firstPersonCamera)
{
    return hiddenByQuickBoy && firstPersonCamera;
}

enum class ClosePath { Forced, PowerArmor, Arm };
inline ClosePath Closing(bool forced, bool armor)
{
    return forced ? ClosePath::Forced : armor ? ClosePath::PowerArmor : ClosePath::Arm;
}

struct State {
    bool quick{};
    bool raising{};
    bool queued{};
    std::uint64_t generation{};
    bool equipmentQueued{};
    bool loadingHolotape{};

    // PipboyManager::OnPipboyOpenAnim also starts a holotape the flat view loads without its animation
    // (PlayPipboyLoadHolotapeAnim, noAnim): dropping that call left Play from the Pip-Boy doing nothing.
    bool PassOpenAnim(bool opening) const { return !raising && (!quick || opening || loadingHolotape); }
    bool PassCloseAnim(bool closing) const { return !raising && (!quick || closing); }

    bool Request(bool focused, bool ready)
    {
        if (!focused || !ready || raising || queued) return false;
        queued = true;
        return true;
    }

    bool Dispatch(std::uint64_t epoch, bool focused)
    {
        if (epoch != generation || !queued) return false;
        queued = false;
        return focused && !raising;
    }

    void Reset()
    {
        quick = raising = queued = equipmentQueued = false;
        ++generation;
    }
};
}
