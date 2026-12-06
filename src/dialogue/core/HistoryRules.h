#pragma once
#include "dialogue/core/DialogueRules.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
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

    inline constexpr std::size_t kCap = 100;

    // shortcut: kept for the game session only, not in the co-save; add a co-save record if players want it across loads.
    class Log {
    public:
        void Begin() {
            if (!entries_.empty() && !entries_.back().Divider()) Push({});
        }

        // A spoken line. Blank text is skipped, and so is the line just logged: the engine sends a shared response's begin
        // twice (for the info and for the info holding its lines).
        bool Add(std::string speaker, std::string_view text, bool player) {
            const auto first = text.find_first_not_of(" \t\r\n");
            if (first == std::string_view::npos) return false;
            text = text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
            if (!entries_.empty() && entries_.back().text == text && entries_.back().speaker == speaker) return false;
            Push({std::move(speaker), std::string(text), player});
            return true;
        }

        void Clear() { entries_.clear(); }
        const std::deque<Entry>& Entries() const { return entries_; }

    private:
        void Push(Entry entry) {
            entries_.push_back(std::move(entry));
            while (entries_.size() > kCap || entries_.front().Divider()) entries_.pop_front();
        }

        std::deque<Entry> entries_;
    };

    // The panel shows the newest entry at its bottom with `offset` newer ones scrolled away below it, and as many older
    // ones above as fit `maxHeight` (always at least one). `heights` are the entries' heights, oldest first.
    struct Window {
        std::size_t first{}, last{};  // [first, last)
        friend bool operator==(Window, Window) = default;
    };
    inline Window Fit(std::span<const float> heights, int offset, float maxHeight) {
        if (heights.empty()) return {};
        const std::size_t last = heights.size() - std::min<std::size_t>(static_cast<std::size_t>(std::max(offset, 0)), heights.size() - 1);
        std::size_t first = last - 1;
        float total = heights[first];
        while (first > 0 && total + heights[first - 1] <= maxHeight) total += heights[--first];
        return {first, last};
    }

    inline int Limit(std::span<const float> heights, float maxHeight) {
        std::size_t fit = 0;
        float total = 0;
        while (fit < heights.size() && (fit == 0 || total + heights[fit] <= maxHeight)) total += heights[fit++];
        return static_cast<int>(heights.size() - fit);
    }

    inline int Scroll(int offset, int delta, int limit) { return std::clamp(offset + delta, 0, std::max(limit, 0)); }

    // H / pad Y show it, Page Up / L1 and Page Down / R1 scroll. FO4's wheel takes Y, so the pad shows it with the
    // right stick. The mouse wheel scrolls it over the panel, and anywhere on FO4's wheel, which has no use for it.
    enum class Key { None, Toggle, Older, Newer };
    inline constexpr std::uint32_t kPadToggle = 0x0080, kPadOlder = 0x0100, kPadNewer = 0x0200;  // XInput RS click, LB, RB

    // `toggleKey` / `toggleModifiers`: the bound key (Shift 1, Ctrl 2, Alt 4), exactly as held (`heldModifiers`).
    inline Key ReadKey(Device device, std::uint32_t code, int toggleKey, int toggleModifiers, int heldModifiers, bool shown, bool overPanel,
                       bool wheelLayout) {
        switch (device) {
        case Device::Keyboard:
            if (toggleKey && static_cast<int>(code) == toggleKey && heldModifiers == toggleModifiers) return Key::Toggle;
            if (!shown) return Key::None;
            return code == 0x21 ? Key::Older : code == 0x22 ? Key::Newer : Key::None;
        case Device::Gamepad:
            if (code == kPadToggle) return Key::Toggle;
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
