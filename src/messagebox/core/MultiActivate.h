#pragma once
// MultiActivateMenu: up to four choices for what the crosshair is on (a perk's Activate Choice, a commanded companion's
// Talk / Trade). A cross, one per button: A on Down, B on Right, X on Left, Y on Up; or the dialogue's list, when that is on.
#include <algorithm>
#include <array>
#include <span>
#include <string>
#include <string_view>

namespace fusionhud::messagebox {
    // FadeHolder_mc's children in MultiActivateManager::BUTTON_INDEX order (the index onButtonRelease takes).
    inline constexpr std::array<std::string_view, 4> kMultiActivateClips{"A", "B", "X", "Y"};

    struct Choice {
        int button{};  // BUTTON_INDEX
        std::string label;
        bool enabled = true;
        bool pressed = false;  // the key is down, or the mouse is over it (the stock hint lights up for both)
        float x{}, y{}, width{}, height{};  // the stock hint's box on the 1280 x 720 stage, which takes the mouse
    };

    struct Box {
        float x{}, y{}, width{}, height{};
    };

    // On the 1280 x 720 stage, above the subtitles. The keys keep their places whatever the labels.
    inline constexpr float kCrossX = 640, kCrossY = 470, kCrossKey = 24, kCrossPitch = 26, kCrossLabel = 20, kCrossGap = 4;
    struct CrossCell {
        Box box;                // the key and its label
        float keyX{}, keyY{};   // the key's corner
        float textX{}, textY{}; // the label row's anchor and top: its left end (B), right end (X) or middle (A, Y)
    };
    inline CrossCell CellOf(int button, float labelWidth) {
        constexpr std::array<std::array<float, 2>, 4> kDirection{{{0, 1}, {1, 0}, {-1, 0}, {0, -1}}};
        const auto [dx, dy] = kDirection[static_cast<std::size_t>(button) & 3];
        const float x = kCrossX + dx * kCrossPitch - kCrossKey / 2, y = kCrossY + dy * kCrossPitch - kCrossKey / 2;
        if (dy != 0) {
            const float width = std::max(kCrossKey, labelWidth), top = dy < 0 ? y - kCrossLabel : y;
            return {{kCrossX - width / 2, top, width, kCrossKey + kCrossLabel}, x, y, kCrossX, dy < 0 ? top : y + kCrossKey};
        }
        const float width = kCrossKey + kCrossGap + labelWidth, textY = kCrossY - kCrossLabel / 2;
        if (dx < 0) return {{x - kCrossGap - labelWidth, y, width, kCrossKey}, x, y, x - kCrossGap, textY};
        return {{x, y, width, kCrossKey}, x, y, x + kCrossKey + kCrossGap, textY};
    }

    inline Box CrossPanel(std::span<const CrossCell> cells, float pad) {
        float half = kCrossPitch + kCrossKey / 2, top = kCrossY, bottom = kCrossY;
        for (const auto& [box, keyX, keyY, textX, textY] : cells) {
            half = std::max({half, kCrossX - box.x, box.x + box.width - kCrossX});
            top = std::min(top, box.y);
            bottom = std::max(bottom, box.y + box.height);
        }
        return {kCrossX - half - pad, top - pad, 2 * (half + pad), bottom - top + 2 * pad};
    }
}
