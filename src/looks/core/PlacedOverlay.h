#pragma once
#include <array>
#include <string>

namespace fusionhud::looks::body {
    struct PlacedOverlay {
        std::string id;  // a pack's, kept while the pack is missing
        int priority = 0;  // the higher is drawn over the lower, the later over the earlier
        std::array<float, 4> tint{};  // red, green, blue, alpha; all 0: none
        std::array<float, 2> offset{}, scale{1, 1};  // of the texture coordinates
        int uid = 0;  // a script's handle; 0: none yet
        bool operator==(const PlacedOverlay&) const = default;
    };
}
