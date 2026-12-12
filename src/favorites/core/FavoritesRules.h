#pragma once
#include "core/FavoritesWheel.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace fusionhud::favorites {
    // The quick inventory list under a stick or mouse: mouse motion in 24-pixel steps; the stick steps once, waits 300 ms,
    // then repeats every 100 ms, and starts over in the dead zone.
    struct ListSteering {
        float motion{};
        int held{};
        std::uint64_t next{};

        int Mouse(float dy) {
            motion += dy;
            const int steps = static_cast<int>(std::trunc(motion / 24));
            motion -= static_cast<float>(steps) * 24.0F;
            return steps;
        }

        // y is screen down.
        int Stick(float y, std::uint64_t milliseconds) {
            const int direction = std::isfinite(y) && std::abs(y) >= 0.55F ? (y > 0 ? 1 : -1) : 0;
            if (direction != held) {
                held = direction;
                next = milliseconds + 300;
                return direction;
            }
            if (!direction || milliseconds < next) return 0;
            next = milliseconds + 100;
            return direction;
        }
    };

    enum class WheelDevice { kKeyboard, kMouse, kGamepad, kOther };

    struct WheelButton {
        const char* action{};
        bool consume{};
    };

    // FavoritesMenu's input layer disables the Click user event and its menu context maps none of the wheel's keys, so
    // the wheel reads these buttons raw. Buttons act on release so the release cannot reach gameplay after Use, Inspect
    // or Tent closes the menu; wheel steps have no release. Codes: keyboard virtual keys, mouse button ids, XInput masks.
    inline WheelButton ReadWheelButton(WheelDevice device, std::uint32_t code, bool pressed, bool released) {
        const char* action{};
        switch (device) {
        case WheelDevice::kMouse:
            if (code == 0x800 || code == 0x900) return {pressed ? (code == 0x800 ? "Previous" : "Next") : nullptr, true};
            if (code == 0x0) action = "Click";
            // No cursor over the native wheel: the right button is the mouse's way back out.
            else if (code == 0x1) action = "Cancel";
            break;
        case WheelDevice::kKeyboard:
            if (code == 0x20) action = "Accept";
            else if (code == 0x43) action = "Change";
            else if (code == 0x58) action = "Inspect";
            else if (code == 0x54) action = "Tent";
            else if (code == 0x47) action = "LeftHand";
            else if (code == 0x2E) action = "Remove";
            // The hidden stock movie assigns its own highlighted entry to a pressed number key.
            else if ((code >= 0x30 && code <= 0x39) || code == 0xBD || code == 0xBB) return {nullptr, true};
            break;
        case WheelDevice::kGamepad:
            if (code == 0x200) action = "Change";
            else if (code == 0x80) action = "Inspect";
            else if (code == 0x8000) action = "Tent";
            else if (code == 0x40) action = "LeftHand";
            else if (code == 0x20) action = "Remove";
            break;
        case WheelDevice::kOther:
            break;
        }
        return {released ? action : nullptr, action != nullptr};
    }

    // The menu context's user events (Enter, E, Tab, F, arrows, A/B, the d-pad). The native wheel takes them, both edges,
    // so the hidden stock movie never acts on its own selection. Quickkeys and Cancel act on release: FO4 opens favorites
    // on release, and closing on press would let that release reopen it. Directions come only from the arrows and the
    // d-pad: the context also maps them to WASD, which must keep moving the player.
    inline WheelButton ReadWheelEvent(WheelDevice device, std::uint32_t code, std::string_view event, bool pressed, bool released,
                                      bool listOpen, bool cross = false) {
        if (event == "Quickkeys") return {released ? "Close" : nullptr, true};
        if (event == "Cancel") return {released ? "Cancel" : nullptr, true};
        if (event == "Accept" || event == "Activate") return {pressed ? "Accept" : nullptr, true};
        const bool direction = event == "Up" || event == "Down" || event == "Left" || event == "Right";
        const bool arrow = (device == WheelDevice::kKeyboard && code >= 0x25 && code <= 0x28) ||
                           (device == WheelDevice::kGamepad && code >= 0x1 && code <= 0x8);
        if (!direction || !arrow) return {};
        if (cross && !listOpen) {
            const char* action = event == "Up" ? "Up" : event == "Down" ? "Down" : event == "Left" ? "Left" : "Right";
            return {pressed ? action : nullptr, true};
        }
        const char* action{};
        if (event == "Up" || (!listOpen && event == "Left")) action = "Previous";
        else if (event == "Down" || (!listOpen && event == "Right")) action = "Next";
        return {pressed ? action : nullptr, true};
    }

    enum class Extra { None, PrevWheel, NextWheel, Rename, Finish, Abort, Erase, PrevCategory, NextCategory, Sort, Change };
    struct ExtraButton {
        Extra action = Extra::None;
        bool consume = false;
    };
    // Acts on press, consumes both edges. Renaming takes the whole keyboard (text arrives as character events); the open
    // list takes the arrows, F1, Backspace and every typing key (its search), and the bumpers and X on a pad; with
    // several wheels the bumpers, the mouse wheel and R change or rename wheels, so Change moves to the pad's X.
    inline ExtraButton ReadExtraButton(WheelDevice device, std::uint32_t code, bool pressed, bool listOpen, bool multi, bool renaming) {
        const auto on = [pressed](Extra action) { return ExtraButton{pressed ? action : Extra::None, true}; };
        const bool keyboard = device == WheelDevice::kKeyboard, pad = device == WheelDevice::kGamepad;
        if (renaming) {
            if (!keyboard) return {};
            if (code == 0x0D) return on(Extra::Finish);
            if (code == 0x1B) return on(Extra::Abort);
            if (code == 0x08) return on(Extra::Erase);
            return {Extra::None, true};
        }
        if (listOpen) {
            if (pad && code == 0x100) return on(Extra::PrevCategory);
            if (pad && code == 0x200) return on(Extra::NextCategory);
            if (pad && code == 0x4000) return on(Extra::Sort);
            if (!keyboard) return {};
            if (code == 0x25) return on(Extra::PrevCategory);
            if (code == 0x27) return on(Extra::NextCategory);
            if (code == 0x70) return on(Extra::Sort);
            if (code == 0x08) return on(Extra::Erase);
            if ((code >= 0x30 && code <= 0x5A) || (code >= 0xBA && code <= 0xDF)) return {Extra::None, true};
            return {};
        }
        if (!multi) return {};
        if (pad && code == 0x100) return on(Extra::PrevWheel);
        if (pad && code == 0x200) return on(Extra::NextWheel);
        if (pad && code == 0x4000) return on(Extra::Change);
        if (device == WheelDevice::kMouse && code == 0x800) return on(Extra::PrevWheel);
        if (device == WheelDevice::kMouse && code == 0x900) return on(Extra::NextWheel);
        if (keyboard && code == 0x52) return on(Extra::Rename);
        return {};
    }

    inline int WheelCount(std::string_view setting) {
        for (const int count : {1, 6, 8})
            if (setting == std::to_string(count)) return count;
        return 4;
    }

    inline constexpr std::size_t kWheelNameBytes = 24;
    inline void AppendText(std::string& text, std::uint32_t ch, std::size_t limit) {
        char bytes[4];
        std::size_t n = 0;
        if (ch < 0x20 || ch == 0x7F || ch > 0x10FFFF) return;
        if (ch < 0x80) bytes[n++] = static_cast<char>(ch);
        else if (ch < 0x800) { bytes[n++] = static_cast<char>(0xC0 | ch >> 6); bytes[n++] = static_cast<char>(0x80 | (ch & 0x3F)); }
        else if (ch < 0x10000) {
            bytes[n++] = static_cast<char>(0xE0 | ch >> 12);
            bytes[n++] = static_cast<char>(0x80 | (ch >> 6 & 0x3F));
            bytes[n++] = static_cast<char>(0x80 | (ch & 0x3F));
        } else {
            bytes[n++] = static_cast<char>(0xF0 | ch >> 18);
            bytes[n++] = static_cast<char>(0x80 | (ch >> 12 & 0x3F));
            bytes[n++] = static_cast<char>(0x80 | (ch >> 6 & 0x3F));
            bytes[n++] = static_cast<char>(0x80 | (ch & 0x3F));
        }
        if (text.size() + n <= limit) text.append(bytes, n);
    }
    inline void EraseText(std::string& text) {
        while (!text.empty() && (static_cast<unsigned char>(text.back()) & 0xC0) == 0x80) text.pop_back();
        if (!text.empty()) text.pop_back();
    }

    inline std::optional<fusionui::core::wheel::Command> CommandFor(std::string_view action) {
        using enum fusionui::core::wheel::Command;
        constexpr std::pair<std::string_view, fusionui::core::wheel::Command> kCommands[]{
            {"Click", Accept}, {"Accept", Accept}, {"Cancel", Cancel}, {"Close", Close},   {"Next", Next},
            {"Previous", Previous}, {"Change", Change}, {"Inspect", Inspect}, {"Tent", Tent}, {"LeftHand", LeftHand}, {"Remove", Remove}, {"Up", Previous},
            {"Down", Next},    {"Left", Previous}, {"Right", Next}};
        for (const auto& [name, command] : kCommands)
            if (name == action) return command;
        return std::nullopt;
    }

    // PipboyInventoryData::ITEM_ICON_ID names (0 .. kMax).
    inline constexpr std::array<std::string_view, 60> kItemIcons{
        "UnknownIcon", "radialIconEmpty", "PistolIcon", "LaserPistolIcon", "PlasmaPistolIcon", "ShotgunIcon", "RifleIcon",
        "AssaultRifleIcon", "GaussRifleIcon", "LaserMusketIcon", "LaserRifleIcon", "PlasmaRifleIcon", "OneHandMeleeIcon",
        "TwoHandMeleeIcon", "HandToHandIcon", "MissileLauncherIcon", "FatmanIcon", "MinigunIcon", "GatlingLaserIcon",
        "CryolatorIcon", "FlamerIcon", "FlareGunIcon", "GammaGunIcon", "JunkJetIcon", "RailwayRifleIcon", "SyringerIcon",
        "BroadsiderIcon", "AlienBlasterIcon", "RipperIcon", "ShishkebabIcon", "ThrownWeaponIcon", "MineIcon",
        "BottlecapMineIcon", "CryoMineIcon", "CryoGrenadeIcon", "PlasmaMineIcon", "PlasmaGrenadeIcon", "PulseMineIcon",
        "PulseGrenadeIcon", "MolotovIcon", "NukaGrenadeIcon", "RepairKitIcon", "SurgeryKitIcon", "ArmorIcon", "GlovesIcon",
        "HelmetIcon", "BookIcon", "ClothesIcon", "AmmoIcon", "AdrenalineIcon", "DiseaseIcon", "SleepIcon", "HungerIcon",
        "ThirstIcon", "ChemsIcon", "StimpakIcon", "FoodIcon", "AlcoholIcon", "StealthBoyIcon", "UnknownIcon"};

    inline std::string_view ItemIconName(std::uint32_t id) { return id > 1 && id < kItemIcons.size() ? kItemIcons[id] : "UnknownIcon"; }

    inline const char* WheelIconKey(std::string_view icon) {
        constexpr struct {
            std::string_view icon;
            const char* key;
        } kKeys[]{
            {"PistolIcon", "item.type.pistol"}, {"LaserPistolIcon", "item.type.pistol"}, {"PlasmaPistolIcon", "item.type.pistol"},
            {"FlareGunIcon", "item.type.pistol"}, {"AlienBlasterIcon", "item.type.pistol"},
            {"ShotgunIcon", "item.type.rifle"}, {"RifleIcon", "item.type.rifle"}, {"AssaultRifleIcon", "item.type.rifle"},
            {"GaussRifleIcon", "item.type.rifle"}, {"LaserMusketIcon", "item.type.rifle"}, {"LaserRifleIcon", "item.type.rifle"},
            {"PlasmaRifleIcon", "item.type.rifle"}, {"RailwayRifleIcon", "item.type.rifle"}, {"SyringerIcon", "item.type.rifle"},
            {"GammaGunIcon", "item.type.rifle"}, {"JunkJetIcon", "item.type.rifle"},
            {"MissileLauncherIcon", "item.type.heavy"}, {"FatmanIcon", "item.type.heavy"}, {"MinigunIcon", "item.type.heavy"},
            {"GatlingLaserIcon", "item.type.heavy"}, {"CryolatorIcon", "item.type.heavy"}, {"FlamerIcon", "item.type.heavy"},
            {"BroadsiderIcon", "item.type.heavy"},
            {"OneHandMeleeIcon", "item.type.melee"}, {"TwoHandMeleeIcon", "item.type.melee"}, {"RipperIcon", "item.type.melee"},
            {"ShishkebabIcon", "item.type.melee"}, {"HandToHandIcon", "item.type.unarmed"},
            {"ThrownWeaponIcon", "item.type.thrown"}, {"MineIcon", "item.type.thrown"}, {"BottlecapMineIcon", "item.type.thrown"},
            {"CryoMineIcon", "item.type.thrown"}, {"CryoGrenadeIcon", "item.type.thrown"}, {"PlasmaMineIcon", "item.type.thrown"},
            {"PlasmaGrenadeIcon", "item.type.thrown"}, {"PulseMineIcon", "item.type.thrown"}, {"PulseGrenadeIcon", "item.type.thrown"},
            {"MolotovIcon", "item.type.thrown"}, {"NukaGrenadeIcon", "item.type.thrown"},
            {"ArmorIcon", "item.type.apparel"}, {"GlovesIcon", "item.type.apparel"}, {"ClothesIcon", "item.type.apparel"},
            {"HelmetIcon", "item.type.helmet"}, {"BookIcon", "item.type.book"}, {"AmmoIcon", "item.type.ammo"},
            {"StimpakIcon", "item.type.stimpak"}, {"SurgeryKitIcon", "item.type.stimpak"},
            {"ChemsIcon", "item.type.chem"}, {"AdrenalineIcon", "item.type.chem"}, {"StealthBoyIcon", "item.type.chem"},
            {"FoodIcon", "item.type.food"}, {"HungerIcon", "item.type.food"},
            {"ThirstIcon", "item.type.drink"}, {"AlcoholIcon", "item.type.drink"},
        };
        for (const auto& entry : kKeys)
            if (entry.icon == icon) return entry.key;
        return "item.type.misc";
    }
}
