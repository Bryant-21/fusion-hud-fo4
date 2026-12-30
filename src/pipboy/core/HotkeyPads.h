#pragma once
// Every page keeps A / B, X / Y, RB and LT / RT (ControlMap's PrevPage / NextPage), the D-pad and Start for itself, and
// L3 / R3 / LB wherever its stock hints show them (INV's SORT and INSPECT, CYCLE DAMAGE and COMPONENT VIEW).
// The modifier is the button the game maps to Select in the Pip-Boy (View), which no page uses: a tap switches the
// view, and held it makes a chord with the next button pressed (View + X locks). A hotkey keeps the button it asks for
// when the page leaves it free and no earlier hotkey took it; the rest get the next free chord.
#include "fusionui/Abi.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fusionhud::pipboy::hotkeypads {
// RE::BS_BUTTON_CODE gamepad values.
inline constexpr std::uint32_t kDpadUp = 0x10001, kDpadDown = 0x10002, kDpadLeft = 0x10004, kDpadRight = 0x10008,
                               kStart = 0x10010, kBack = 0x10020, kL3 = 0x10040, kR3 = 0x10080, kLB = 0x10100,
                               kRB = 0x10200, kLT = 0x10009, kRT = 0x1000A, kA = 0x11000, kB = 0x12000, kX = 0x14000,
                               kY = 0x18000;
inline constexpr std::uint32_t kGamepadBase = 0x10000;  // BS_BUTTON_CODE = ControlMap's gamepad input key + this

struct Pad {
    std::uint32_t button{};  // 0: none
    std::uint32_t chord{};   // the modifier, held before `button`; 0: `button` alone
    bool operator==(const Pad&) const = default;
};

inline constexpr std::array kEveryPage{kA, kB, kX, kY, kRB, kLT, kRT, kDpadUp, kDpadDown, kDpadLeft, kDpadRight, kStart};
inline constexpr std::array kChordPool{kA, kLB, kRB, kDpadLeft, kDpadRight};

inline std::uint32_t FromGlyph(std::uint32_t pad)
{
    static constexpr std::array<std::uint32_t, FUSIONUI_PAD_COUNT> kCodes{
        kA, kB, kX, kY, kLB, kRB, kLT, kRT, kBack, kStart, kL3, kR3, kDpadUp, kDpadDown, kDpadLeft, kDpadRight};
    return pad < kCodes.size() ? kCodes[pad] : 0;
}

// The modifier from ControlMap's Select input key in the Pip-Boy's context (0x20, View, unless a custom control map
// moved it); View when that is no button (ControlMap::kInvalid 0xFF, or a trigger or stick axis).
inline std::uint32_t Modifier(std::uint32_t selectInputKey)
{
    return std::has_single_bit(selectInputKey) && selectInputKey <= 0x8000 ? kGamepadBase | selectInputKey : kBack;
}

inline std::vector<Pad> Assign(const std::vector<Pad>& provided, const std::vector<std::uint32_t>& taken, std::uint32_t modifier)
{
    std::vector<Pad> out(provided.size());
    const auto has = [](const auto& range, std::uint32_t button) { return std::ranges::find(range, button) != range.end(); };
    const bool chords = modifier && !has(taken, modifier) && !has(kEveryPage, modifier);
    const auto free = [&](Pad pad) {
        if (!pad.button || std::ranges::find(out, pad) != out.end()) return false;
        if (pad.chord) return chords && pad.chord == modifier && pad.button != modifier;
        return !has(kEveryPage, pad.button) && !has(taken, pad.button);
    };
    for (std::size_t i = 0; i < provided.size(); ++i)
        if (free(provided[i])) out[i] = provided[i];
    for (auto& pad : out) {
        for (const auto button : kChordPool)
            if (!pad.button && free({button, modifier})) pad = {button, modifier};
        for (const auto button : {kL3, kR3})
            if (!pad.button && free({button, 0})) pad = {button, 0};
    }
    return out;
}

// Input thread. The modifier's press and release are the hotkeys' whenever a pad uses it: releasing it with no other
// button pressed fires its tap, and a button pressed while it is down fires that chord. A button that fired keeps its
// held repeats and release from the page and from gameplay: an AFTER_CLOSE hint closes the Pip-Boy on the press, and the
// View release would then reach gameplay as TogglePOV, switching the camera under the closing Pip-Boy.
class Chords {
public:
    struct Step {
        bool swallow{};
        std::optional<Pad> fire;
    };

    // Whether this button's events are already the hotkeys'; they stay so even when another handler disabled them.
    bool Owns(std::uint32_t button, std::uint32_t modifier) const
    {
        return (down_ && button == modifier) || std::ranges::find(held_, button) != held_.end();
    }

    // The modifier's release never came.
    void Lapsed() { down_ = false; }

    template <class CanFire>
    Step Button(std::uint32_t button, bool justPressed, bool released, std::uint32_t modifier, const std::vector<Pad>& pads, CanFire&& canFire)
    {
        if (const auto held = std::ranges::find(held_, button); held != held_.end()) {
            if (!justPressed) {
                if (released) held_.erase(held);
                return {true};
            }
            held_.erase(held);  // its release never came (another handler stopped it): a new press starts over
        }
        const auto offered = [&](Pad pad) { return std::ranges::find(pads, pad) != pads.end(); };
        if (modifier && button == modifier) {
            if (justPressed) {
                down_ = std::ranges::any_of(pads, [&](Pad pad) { return pad.chord == modifier || pad == Pad{modifier, 0}; });
                used_ = false;
                return {down_};
            }
            if (!down_) return {};
            if (!released) return {true};
            down_ = false;
            if (const Pad tap{modifier, 0}; !used_ && offered(tap) && canFire(tap)) return {true, tap};
            return {true};
        }
        if (!justPressed) return {};
        const Pad pad{button, down_ ? modifier : 0};
        used_ = used_ || down_;
        if (!offered(pad) || !canFire(pad)) return {};
        if (!released) held_.push_back(button);
        return {true, pad};
    }

private:
    std::vector<std::uint32_t> held_;
    bool down_{}, used_{};
};

// A held button sends an event every frame. Its release never arrives when a window over the Pip-Boy or a loss of focus
// takes it, so a button that has gone quiet is up.
class HeldButton {
public:
    using Clock = std::chrono::steady_clock;
    void Event(bool released, Clock::time_point now) { seen_ = released ? std::nullopt : std::optional{now}; }
    bool Down(Clock::time_point now) const { return seen_ && now - *seen_ < std::chrono::milliseconds(500); }

private:
    std::optional<Clock::time_point> seen_;
};

class Swallow {
public:
    void Fired(std::uint64_t key, bool released) { held_ = released ? 0 : key; }
    // Whether this event is swallowed. A new press starts over: a release another handler stopped never arrives.
    bool Take(std::uint64_t key, bool justPressed, bool released)
    {
        if (!held_ || held_ != key) return false;
        if (justPressed) {
            held_ = 0;
            return false;
        }
        if (released) held_ = 0;
        return true;
    }

private:
    std::uint64_t held_{};
};

inline std::string_view Name(std::uint32_t button)
{
    switch (button) {
    case kBack: return "Xenon_Select";
    case kR3: return "Xenon_R3";
    case kL3: return "Xenon_L3";
    case kA: return "Xenon_A";
    case kB: return "Xenon_B";
    case kX: return "Xenon_X";
    case kY: return "Xenon_Y";
    case kLB: return "Xenon_L1";
    case kRB: return "Xenon_R1";
    case kLT: return "Xenon_L2";
    case kRT: return "Xenon_R2";
    case kStart: return "Xenon_Start";
    case kDpadUp: return "_DPad_Up";
    case kDpadDown: return "_DPad_Down";
    case kDpadLeft: return "_DPad_Left";
    case kDpadRight: return "_DPad_Right";
    default: return "";
    }
}

inline std::string Name(Pad pad)
{
    if (!pad.button || Name(pad.button).empty()) return {};
    if (!pad.chord) return std::string(Name(pad.button));
    return Name(pad.chord).empty() ? std::string{} : std::string(Name(pad.chord)) + "+" + std::string(Name(pad.button));
}
}
