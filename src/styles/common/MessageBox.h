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

    // A key that can press a button is down. A box answers once they are all up, as the stock ones do: the menu under it
    // may act on a key's release (a workbench builds, the workshop picks up the highlighted object), so the release has
    // to end while the box is still open.
    bool AnswerKeyDown();

    // Draws only: the stock movie under it takes the keys, the pad and the mouse. The keyboard keys show as the stock
    // arrows, a pad as its A / B / X / Y. `list`: as the dialogue's list, each row with its button, instead of the cross.
    // Returns each button's box on the 1280 x 720 stage, for the stock hints to match.
    std::array<Box, 4> DrawChoices(std::span<const Choice> choices, bool gamepad, bool list);
}
