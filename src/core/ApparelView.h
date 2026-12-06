#pragma once
// Apparel's model as the front view frames it. Hats, helmets and limb pieces stand upright, but dropped clothing lies
// flat: seen from the front it is a sliver, so a flat model is turned to be seen from above.
#include "fusionframework/icons/Raster.h"

#include <algorithm>
#include <vector>

namespace fusionhud::itemicons {
    inline constexpr float kFlatRatio = 0.35F;

    inline bool LiesFlat(const std::vector<fusionframework::icons::Triangle>& triangles) {
        if (triangles.empty()) return false;
        auto low = triangles.front()[0], high = low;
        for (const auto& triangle : triangles)
            for (const auto& p : triangle) {
                low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
                high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
            }
        return high.z - low.z < kFlatRatio * std::max(high.x - low.x, high.y - low.y);
    }

    // View::Front projects (-x, -z) with depth +y; swapping y and z shows the top, nearer the higher it is.
    inline void TopForFront(std::vector<fusionframework::icons::Triangle>& triangles) {
        for (auto& triangle : triangles)
            for (auto& p : triangle) p = {p.x, p.z, p.y};
    }
}
