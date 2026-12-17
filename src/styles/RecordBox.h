#pragma once
#include <imgui.h>

namespace fusionhud::styles {
    // Adds [min, max] to the open layout part's box without painting it: the part box is taken from the draw list's
    // vertices, and these are fully transparent. AddRectFilled drops a transparent rect, and an alpha-1 one still showed
    // as a faint box over bright scenes (Nexus 1194004).
    inline void RecordBox(ImDrawList* list, ImVec2 min, ImVec2 max) {
        list->PrimReserve(6, 4);
        list->PrimRect(min, max, 0);
    }
}
