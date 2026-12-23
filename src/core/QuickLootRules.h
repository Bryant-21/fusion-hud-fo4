#pragma once
// The engine's quick container refills only five rows, so longer lists draw from a window of our own.
#include <algorithm>
#include <cstdint>

namespace fusionhud::quicklootrules {
    inline constexpr int kMinRows = 5, kMaxRows = 12, kDefaultRows = 5;
    inline int Rows(std::int64_t setting) { return static_cast<int>(std::clamp<std::int64_t>(setting, kMinRows, kMaxRows)); }

    // As the engine's own list: short of the end the last line is "..." and the selection never sits on it.
    struct Window {
        int top{}, items{};
        bool more{};
        bool operator==(const Window&) const = default;
    };
    inline Window Scroll(int count, int rows, int selected, int top) {
        if (count <= rows) return {0, std::max(count, 0), false};
        top = std::clamp(top, 0, count - rows);
        if (selected >= 0 && selected < top) top = selected;
        if (selected > top + rows - 2) top = std::min(selected - rows + 2, count - rows);
        const bool more = top < count - rows;
        return {top, more ? rows - 1 : rows, more};
    }

    // find(oldRow) is that row's index in the new list, or -1.
    template <class Find>
    int Reselect(bool sameList, int selected, int oldCount, int newCount, Find find) {
        if (newCount <= 0) return -1;
        if (!sameList || selected < 0 || selected >= oldCount) return 0;
        for (int at = selected; at < oldCount; ++at)
            if (const int found = find(at); found >= 0) return found;
        for (int at = selected - 1; at >= 0; --at)
            if (const int found = find(at); found >= 0) return found;
        return 0;
    }

    struct Pins {
        bool quest{true}, legendary{true}, caps{true}, ammo{};
    };
    inline constexpr int kUnpinned = 4;
    inline int PinRank(Pins pins, bool quest, bool legendary, bool caps, bool ammo) {
        if (pins.quest && quest) return 0;
        if (pins.legendary && legendary) return 1;
        if (pins.caps && caps) return 2;
        if (pins.ammo && ammo) return 3;
        return kUnpinned;
    }
}
