#pragma once
#include "core/FavoritesWheel.h"
#include "fusionui/screens/IconRun.h"

#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstdint>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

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

    // A d-pad press on the ring: the neighbouring slot that moves furthest toward (dx, dy) (screen y down), so presses
    // follow the icons on screen rather than the slot order. At the slot furthest that way it stays; pressed toward the
    // opposite side, both neighbours tie and it goes clockwise. With nothing selected it takes the slot in that direction.
    inline int RingStep(int slot, int dx, int dy) {
        constexpr int kSlots = fusionui::core::wheel::kSlots;
        if (slot < 0 || slot >= kSlots) return dx > 0 ? 2 : dx < 0 ? 8 : dy > 0 ? 5 : 11;
        // cw::SlotAngle: slot 2 points right, clockwise in 30-degree steps.
        const auto at = [](int s) { const double a = (s - 2) * 3.14159265358979323846 / 6; return std::pair{std::cos(a), std::sin(a)}; };
        const auto [x, y] = at(slot);
        int pick = slot;
        double best = 1e-6;
        for (const int step : {1, -1}) {
            const int next = (slot + step + kSlots) % kSlots;
            const auto [nx, ny] = at(next);
            if (const double gain = (nx - x) * dx + (ny - y) * dy; gain > best + 1e-6) {
                best = gain;
                pick = next;
            }
        }
        return pick;
    }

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
            else if (code == 0x50) action = "Pair";
            else if (code == 0x2E) action = "Remove";
            // The hidden stock movie assigns its own highlighted entry to a pressed number key.
            else if ((code >= 0x30 && code <= 0x39) || code == 0xBD || code == 0xBB) return {nullptr, true};
            break;
        case WheelDevice::kGamepad:
            if (code == 0x200) action = "Change";
            else if (code == 0x80) action = "Inspect";
            else if (code == 0x8000) action = "Tent";
            else if (code == 0x40) action = "LeftHand";
            else if (code == 0x9) action = "Pair";  // the left trigger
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
        // The d-pad keeps its direction on the ring too (RingStep); the arrows there still step through the slot order.
        if ((cross || device == WheelDevice::kGamepad) && !listOpen) {
            const char* action = event == "Up" ? "Up" : event == "Down" ? "Down" : event == "Left" ? "Left" : "Right";
            return {pressed ? action : nullptr, true};
        }
        const char* action{};
        if (event == "Up" || (!listOpen && event == "Left")) action = "Previous";
        else if (event == "Down" || (!listOpen && event == "Right")) action = "Next";
        return {pressed ? action : nullptr, true};
    }

    // [Favorites] bHoldToSelect. FO4 opens favorites on its key's release, so a tap still opens them that way; held this
    // long, the key opens the menu itself and its release uses the highlighted favorite.
    inline constexpr float kHoldToSelectSecs = 0.25F;

    enum class HoldKey { kPass, kOpen, kSwallow };
    // One event of a key that opens favorites (Quickkeys, a d-pad Quickkey*), as FO4's favorites handler gets it outside
    // menus. `opened`: this key's hold opened the menu. Until the key is pressed anew the rest of that hold is swallowed,
    // so its release cannot open the menu again after it closed under the held key.
    inline HoldKey ReadHoldKey(bool enabled, bool opened, bool justPressed, bool down, float heldSecs) {
        if (opened && !justPressed) return HoldKey::kSwallow;
        return enabled && down && heldSecs >= kHoldToSelectSecs ? HoldKey::kOpen : HoldKey::kPass;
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

    // What a wheel's slots hold, by base form (0 none): the item there now, else the one remembered for the slot while none
    // is carried.
    using WheelForms = std::array<std::uint32_t, fusionui::core::wheel::kSlots>;
    inline WheelForms KeptForms(const WheelForms& live, const WheelForms& remembered, const std::set<std::uint32_t>& held) {
        WheelForms kept = live;
        for (std::size_t q = 0; q < kept.size(); ++q)
            if (!kept[q] && !held.contains(remembered[q])) kept[q] = remembered[q];
        return kept;
    }

    inline int WheelCount(std::string_view setting) {
        for (const int count : {1, 6, 8})
            if (setting == std::to_string(count)) return count;
        return 4;
    }

    // A slot can hold a pair: a right-hand weapon and a left-hand item, by base form. Fusion HUD keeps it per wheel and
    // slot, and the engine's quickkey there stays empty, so one weapon can be in several pairs. The saved names name an
    // item that is gone (sold, dropped, or its plugin removed, which loads its form as 0).
    struct Combo {
        std::uint32_t right{}, left{};
        std::string rightName, leftName;
        bool Set() const { return left || !leftName.empty(); }
    };

    // A pair of one form needs two copies.
    inline bool PairCarried(int count, bool sameForm) { return count >= (sameForm ? 2 : 1); }

    struct ComboFacts {
        bool rightCarried{}, leftCarried{}, rightHeld{}, leftHeld{};
    };
    struct ComboPress {
        bool putAway{};  // both in hand: both come out, as a press on an equipped slot does
        bool equipRight{};
        bool equipLeft{};  // in the left hand once the right one is in, which can push it out
        bool rightMissing{}, leftMissing{};
    };
    // One press of a pair's slot: whatever is carried goes in its hand; what is not is named, and the pair stays.
    inline ComboPress PressCombo(const ComboFacts& facts) {
        if (facts.rightHeld && facts.leftHeld) return {.putAway = true};
        return {.equipRight = facts.rightCarried && !facts.rightHeld,
                .equipLeft = facts.leftCarried,
                .rightMissing = !facts.rightCarried,
                .leftMissing = !facts.leftCarried};
    }

    enum class PairKey { None, Save, Clear };
    // The pair key on the selected slot. `handsPair`: the right hand holds a weapon and the left an item a left-hand rule
    // takes; `combo`: the slot holds a pair, `sameAsHands` the one in hand; `taken`: a rule takes the pair's left item.
    // Without a rule there is no key: no pair could be used.
    inline PairKey PairKeyFor(bool handsPair, bool combo, bool sameAsHands, bool taken) {
        if (handsPair && !(combo && sameAsHands)) return PairKey::Save;
        return combo && (handsPair || taken) ? PairKey::Clear : PairKey::None;
    }

    // "Right + Left" from the translated patterns (`pair` takes both names, `missing` one), a missing item marked.
    inline std::string PairTitle(std::string_view pair, std::string_view missing, const std::string& right, bool rightMissing,
                                 const std::string& left, bool leftMissing) {
        const auto mark = [missing](const std::string& name, bool gone) { return gone ? std::vformat(missing, std::make_format_args(name)) : name; };
        const auto shownRight = mark(right, rightMissing), shownLeft = mark(left, leftMissing);
        return std::vformat(pair, std::make_format_args(shownRight, shownLeft));
    }

    // A pair's silhouette: the right hand's item above the left's, each grown to the larger one's size so both read as
    // they would alone; the wheel fits the whole to its icon box. Empty when either has none.
    using IconRun = fusionui::screens::hud::IconRun;
    struct PairRunBounds {
        int x0 = INT_MAX, y0 = INT_MAX, x1 = INT_MIN, y1 = INT_MIN;
        int Size() const { return std::max(x1 - x0, y1 - y0); }
    };
    inline std::vector<IconRun> PairRuns(std::span<const IconRun> right, std::span<const IconRun> left) {
        if (right.empty() || left.empty()) return {};
        const auto bounds = [](std::span<const IconRun> runs) {
            PairRunBounds box;
            for (const auto& run : runs) {
                box.x0 = std::min(box.x0, run.x), box.y0 = std::min(box.y0, run.y);
                box.x1 = std::max(box.x1, run.x + run.length), box.y1 = std::max(box.y1, run.y + 1);
            }
            return box;
        };
        const std::array<std::pair<std::span<const IconRun>, PairRunBounds>, 2> parts{{{right, bounds(right)}, {left, bounds(left)}}};
        const int size = std::max(parts[0].second.Size(), parts[1].second.Size());
        std::vector<IconRun> out;
        int top = 0;
        for (const auto& [runs, box] : parts) {
            const double scale = static_cast<double>(size) / std::max(1, box.Size());
            const int indent = static_cast<int>(std::lround((size - (box.x1 - box.x0) * scale) / 2));
            for (const auto& run : runs) {
                const auto from = static_cast<int>(std::floor((run.y - box.y0) * scale));
                const auto to = std::max(from + 1, static_cast<int>(std::floor((run.y - box.y0 + 1) * scale)));
                const int x = indent + static_cast<int>(std::lround((run.x - box.x0) * scale));
                const int length = std::max(1, static_cast<int>(std::lround(run.length * scale)));
                for (int y = from; y < to; ++y) out.push_back({x, top + y, length, run.alpha, run.color});
            }
            top += static_cast<int>(std::lround((box.y1 - box.y0) * scale)) + std::max(1, size / 8);
        }
        return out;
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
