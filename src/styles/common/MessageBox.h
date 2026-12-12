#pragma once
#include "messagebox/core/MessageBox.h"
#include "messagebox/core/MultiActivate.h"

#include <array>
#include <span>
#include <string>
#include <vector>

namespace fusionhud::messagebox {
    struct View {
        std::string body;
        std::vector<std::string> buttons;
    };

    // [MessageBoxes] bScrollBody, which the plugin sets on the game thread. Off: a long body is cut at the box's cap.
    void SetBodyScroll(bool on);

    // Nothing is pressed until `armed`. Esc / Tab / B press `cancel` when it is a button.
    int Draw(const View& view, int& selected, bool armed, int cancel = -1, int* hovered = nullptr);

    // Draws only: the stock movie under it takes the keys, the pad and the mouse. The keyboard keys show as the stock
    // arrows, a pad as its A / B / X / Y. Returns each button's box on the 1280 x 720 stage, for the stock hints to match.
    std::array<Box, 4> DrawChoices(std::span<const Choice> choices, bool gamepad);
}
