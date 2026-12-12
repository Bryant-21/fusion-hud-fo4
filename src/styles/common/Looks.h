#pragma once
#include "styles/common/LooksLayout.h"

#include <array>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace fusionhud::looks {
    struct Page {
        std::array<int, 5> section{};
        bool inRows = false;
        int row = 0;
        int first = 0;
        int sectionFirst = 0;
        std::string filter;
        std::string presetName;
        std::string name;
        bool nameSeeded = false;
        Parts parts = part::kAll;
        std::uint32_t seenRegion = kNoRegion;   // view.selectedRegion last frame: a change the page did not ask for moves the list
        std::uint32_t askedRegion = kNoRegion;
        int dragging = -1;
        bool turning = false;
        bool sculpting = false;                // the drag opened a SetSculptMode undo point
        bool weightDrag = false;
        bool weightOpen = false;
        layout::ColorEdit color;
        int adjusting = -1;                    // the overlay whose rows are open
        bool discardAsked = false;
        int deleteAsked = -1;                  // the saved preset a first Delete marked; a second deletes it
        std::optional<std::pair<int, int>> preview;
        std::optional<std::pair<int, int>> previewHeld;  // edited under the pointer: not previewed again until it leaves
        bool focusFilter = false, focusName = false, focusPresetName = false;
    };

    std::vector<Action> Menu(const View& view, Page& page);
}
