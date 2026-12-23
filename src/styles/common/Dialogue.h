#pragma once
#include "dialogue/core/DialogueRules.h"
#include "dialogue/core/HistoryRules.h"
#include "fusionui/Abi.h"

#include <imgui.h>

#include <optional>
#include <string>
#include <vector>

namespace fusionhud::dialogue {
    struct Tints {
        Rgb easy = kEasyTint, medium = kMediumTint, hard = kHardTint;
    };

    struct View {
        Layout layout = Layout::Wheel;
        std::vector<Option> options;  // list: in display order; wheel: each on its `slot`
        std::string speaker;
        bool gamepad{};
        bool numbers{};
        bool dim = true;  // options already said draw dimmer (XDI's bDimSpokenOptions)
        float passed = -1;
        Tints tints;
    };

    // `cursor` is in render-target pixels.
    int Draw(const View& view, int highlight, std::optional<ImVec2> cursor);

    struct HistoryView {
        std::vector<history::Entry> entries;
        std::size_t added{};  // Log::Added
        int steps{};          // scrolled since the last frame, towards the older lines
        bool shown{};
        std::string toggleKey;
        std::uint32_t togglePad = FUSIONUI_PAD_RS;
    };
    bool DrawHistory(const HistoryView& history, history::Scroll& scroll, std::optional<ImVec2> cursor);
    // Where the cursor starts for a conversation, in pixels: the screen centre carried by the player's dialogue layout.
    // Call between fusionui::fo4::hud::Begin and End.
    ImVec2 Centre();
}
