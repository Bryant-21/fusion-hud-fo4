#pragma once
#include "styles/ConditionFill.h"

namespace fusionui::styles {
    inline void RightCondition(ImDrawList* list, ImVec2 a, ImVec2 b, float value, float threshold, ImU32 ink) {
        if (!(value > 0) || b.x <= a.x || b.y <= a.y) return;
        const float left = b.x - (b.x - a.x) * std::min(value, 1.0F);
        if (value > 1 || !(threshold > 0 && threshold < 1)) {
            list->AddRectFilled({left, a.y}, b, ink);
            return;
        }
        // Clip the full silhouette so wear never moves the threshold.
        list->PushClipRect({left, a.y}, b, true);
        ConditionFill(list, a, b, 1.0F, 1.0F - threshold, ink, ink);
        list->PopClipRect();
    }
}
