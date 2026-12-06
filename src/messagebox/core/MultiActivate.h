#pragma once
// MultiActivateMenu: up to four choices for what the crosshair is on (a perk's Activate Choice, a commanded companion's
// Talk / Trade). The stock movie lays them out as a cross, one per button: A on Down, B on Right, X on Left, Y on Up.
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
        float x{}, y{}, width{}, height{};  // the stock hint's box on the 1280 x 720 stage
    };

    // A and B read "KEY) LABEL"; X and Y are right-justified, "LABEL (KEY".
    inline bool KeyFirst(int button) { return button < 2; }

    struct Box {
        float x{}, y{}, width{}, height{};
    };
    inline Box ChoicesBox(std::span<const Choice> choices, float pad) {
        if (choices.empty()) return {};
        float left = choices.front().x, top = choices.front().y, right = left + choices.front().width, bottom = top + choices.front().height;
        for (const auto& choice : choices) {
            left = std::min(left, choice.x);
            top = std::min(top, choice.y);
            right = std::max(right, choice.x + choice.width);
            bottom = std::max(bottom, choice.y + choice.height);
        }
        return {left - pad, top - pad, right - left + 2 * pad, bottom - top + 2 * pad};
    }
}
