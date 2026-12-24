#pragma once

#include "fusionframework/Config.h"
#include <algorithm>
#include <atomic>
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

// yaw turns the display about the camera's up axis (radians, x toward y).
struct ScreenTransform { float x, y, z, scale, yaw{}; };
struct Point3 { float x, y, z; };

enum class Style { Offset = 0, Fullscreen = 1 };
inline Style StyleFrom(std::int64_t value)
{
    return value == 1 ? Style::Fullscreen : Style::Offset;
}

// Fusion HUD's own display panel (tools/quick_boy_screen.py): half its width and height, how much nearer its side edges
// sit than its centre, and its yaw toward the right hand.
constexpr float kPanelHalfWidth = 77.0F, kPanelHalfHeight = 50.0F, kPanelBow = 4.0F, kPanelYaw = 0.21816616F;
// Interface3D::Renderer::SetupCamera's frustum half-height, tan(fDefaultFOV x 0.15 degrees), at FO4's default
// fDefaultFOV of 80. The half-width is this times the screen aspect: a wider screen sees more, never less height.
constexpr float kUiHalfTan = 0.21255656F;
constexpr float kFullscreenDepth = 360.0F, kFullscreenHeight = 0.9F, kFullscreenWidth = 0.95F;
// Share of the view's half-height Fullscreen sits above its centre, so the bottom hint bar clears the Pip-Boy's last row.
constexpr float kFullscreenRise = 0.1F;

// GFx Event/MouseEvent layout.
struct MouseEvent {
    std::uint32_t type, modifiers;
    float x, y, wheel;
    std::uint32_t button, index;
};
static_assert(sizeof(MouseEvent) == 28);

// How far from the camera the panel's bowed, yawed left edge sits in Offset (tools/quick_boy_screen.py, at y = 350).
constexpr float kOffsetEdgeDepth = 340.43F;

// The view keeps its height and widens with the aspect, so Offset slides the panel by the half-width gained at its
// left edge's depth: the edge keeps 16:9's margin on every screen instead of drifting toward the centre.
inline ScreenTransform ScreenPlacement(float aspect, float scale = 1.0F)
{
    return {-(aspect - 16.0F / 9.0F) * kUiHalfTan * kOffsetEdgeDepth, 350.0F, -50.0F, std::clamp(scale, kMinScale, kMaxScale)};
}

// halfTanX / halfTanY: the flat view camera's frustum at unit distance.
inline ScreenTransform FullscreenPlacement(Point3 center, float halfTanX, float halfTanY)
{
    // Solves share = half * k / ((depth - bow * k) * halfTan) for k: the bowed side edges are the nearest part.
    const auto fit = [](float share, float halfTan, float half) {
        return share * halfTan * kFullscreenDepth / (half + share * halfTan * kPanelBow);
    };
    return {-center.x, kFullscreenDepth - center.y, kFullscreenRise * halfTanY * kFullscreenDepth - center.z,
            std::min(fit(kFullscreenHeight, halfTanY, kPanelHalfHeight), fit(kFullscreenWidth, halfTanX, kPanelHalfWidth)),
            -kPanelYaw};
}

// 0 is the Pip-Boy color, 1 a custom one; any other value is Own.
enum class ColorMode { Pipboy = 0, Own = 1, HUD = 2 };
inline ColorMode ColorModeFrom(int value)
{
    return value == 0 ? ColorMode::Pipboy : value == 2 ? ColorMode::HUD : ColorMode::Own;
}

// The arm Pip-Boy draws in the Pip-Boy color, the power armor one in the HUD color, which in power armor is FO4's
// fPAEffectColor (HUDMenuUtils::GetGameplayHUDColor), or a custom scheme's Main. `armor`: in power armor, or Power Armor Look.
enum class ColorSource { Own, Scheme, Pipboy, Picked, PowerArmor, Hud };
inline ColorSource ColorSourceFor(ColorMode mode, bool scheme, bool picked, bool armor)
{
    if (mode == ColorMode::Own) return ColorSource::Own;
    if (scheme) return ColorSource::Scheme;
    if (mode == ColorMode::Pipboy && !armor) return ColorSource::Pipboy;
    if (picked) return ColorSource::Picked;
    return mode == ColorMode::Pipboy ? ColorSource::PowerArmor : ColorSource::Hud;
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
    Style style{Style::Offset};
    bool crt{};
    bool blackBackground{};
    float opacity{1.0F};
    bool solidBlack{};
    bool blur{};
    bool powerArmorLook{};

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
                0,  // the Keybindings page's quickBoyViewKey
                ini.GetBool("QuickBoy", "bPadSwitchesView", true),
                ColorModeFrom(static_cast<int>(ini.GetInt("QuickBoy", "iColorMode", 0))),
                channel("iColorR", 255) << 16 | channel("iColorG", 181) << 8 | channel("iColorB", 66),
                std::clamp(finite("fScale", 1.0), kMinScale, kMaxScale),
                std::clamp(finite("fBrightness", 1.0), 0.5F, 3.0F),
                StyleFrom(ini.GetInt("QuickBoy", "iStyle", 0)), ini.GetBool("QuickBoy", "bCrtEffect", false),
                ini.GetBool("QuickBoy", "bBlackBackground", false), std::clamp(finite("fOpacity", 1.0), 0.3F, 1.0F),
                ini.GetBool("QuickBoy", "bSolidBlackBackground", false), ini.GetBool("QuickBoy", "bBlurBackground", false),
                ini.GetBool("QuickBoy", "bPowerArmorLook", false)};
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

// The player's animation graph thread reads quick, raising and generation while UI tasks write them.
struct State {
    std::atomic<bool> quick{};
    std::atomic<bool> raising{};
    bool queued{};
    // The rising arm drops FO4's close, so one asked for meanwhile waits until it is up.
    bool closeQueued{};
    std::atomic<std::uint64_t> generation{};
    bool equipmentQueued{};
    bool loadingHolotape{};

    // PipboyManager::OnPipboyOpenAnim also starts a holotape the flat view loads without its animation
    // (PlayPipboyLoadHolotapeAnim, noAnim); without that call Play from the Pip-Boy does nothing.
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
        quick = raising = queued = closeQueued = equipmentQueued = false;
        ++generation;
    }
};
}
