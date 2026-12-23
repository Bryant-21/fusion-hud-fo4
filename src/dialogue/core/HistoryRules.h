#pragma once
#include "dialogue/core/DialogueRules.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <span>
#include <string>
#include <string_view>

namespace fusionhud::dialogue::history {
    struct Entry {
        std::string speaker, text;  // no text: a divider between conversations
        bool player{};
        bool Divider() const { return text.empty(); }
        friend bool operator==(const Entry&, const Entry&) = default;
    };

    // The dialogue panel shows this many of the newest lines (journal::Journal::Recent).
    inline constexpr std::size_t kCap = 100;

    // Where the panel is scrolled to. Its bottom edge lies `drawn` above the end of the newest entry, easing to `target`.
    struct Scroll {
        static constexpr float kStep = 60;  // three lines

        float target{}, drawn{};
        std::size_t seen{};  // journal::Journal::Added when last updated

        // `heights` are the entries' heights, oldest first; `steps` towards the older ones.
        void Update(std::span<const float> heights, std::size_t added, int steps, float viewHeight, float seconds) {
            const auto fresh = std::min(added - seen, heights.size());
            seen = added;
            const float grown = std::accumulate(heights.end() - static_cast<std::ptrdiff_t>(fresh), heights.end(), 0.0F);
            if (target > 0) target += grown;
            drawn += grown;
            const float limit = std::max(std::accumulate(heights.begin(), heights.end(), 0.0F) - viewHeight, 0.0F);
            target = std::clamp(target + static_cast<float>(steps) * kStep, 0.0F, limit);
            drawn += (target - drawn) * (1 - std::exp(-18 * seconds));
            if (std::abs(target - drawn) < 0.5F) drawn = target;
            drawn = std::clamp(drawn, 0.0F, limit);
        }
    };

    // H / pad Y show it, Page Up / L1 and Page Down / R1 scroll. FO4's wheel takes Y, so the pad shows it with the
    // right stick. The mouse wheel scrolls it over the panel, and anywhere on FO4's wheel, which has no use for it.
    enum class Key { None, Toggle, Older, Newer };
    inline constexpr std::uint32_t kPadToggle = 0x0080, kPadOlder = 0x0100, kPadNewer = 0x0200;  // XInput RS click, LB, RB

    // `toggleKey` / `toggleModifiers`: the bound key (Shift 1, Ctrl 2, Alt 4), exactly as held (`heldModifiers`); `padToggle`
    // the bound XInput button, 0 for none.
    inline Key ReadKey(Device device, std::uint32_t code, int toggleKey, int toggleModifiers, int heldModifiers, bool shown, bool overPanel,
                       bool wheelLayout, std::uint32_t padToggle = kPadToggle) {
        switch (device) {
        case Device::Keyboard:
            if (toggleKey && static_cast<int>(code) == toggleKey && heldModifiers == toggleModifiers) return Key::Toggle;
            if (!shown) return Key::None;
            return code == 0x21 ? Key::Older : code == 0x22 ? Key::Newer : Key::None;
        case Device::Gamepad:
            if (padToggle && code == padToggle) return Key::Toggle;
            if (!shown) return Key::None;
            return code == kPadOlder ? Key::Older : code == kPadNewer ? Key::Newer : Key::None;
        case Device::Mouse:
            if (!shown || !(overPanel || wheelLayout)) return Key::None;
            return code == 0x800 ? Key::Older : code == 0x900 ? Key::Newer : Key::None;
        case Device::Other: break;
        }
        return Key::None;
    }
}
