#pragma once
#include <algorithm>

namespace fusionhud::itemmark {
    struct Mark {
        int stars{};
        bool unique{};
        bool operator==(const Mark&) const = default;
    };

    // The larger star count wins, the gem shows if any source has it, and a vanilla legendary flag is at least one star.
    inline Mark Merge(int labelStars, bool labelUnique, int providedStars, bool providedUnique, bool vanillaLegendary = false) {
        return {std::clamp(std::max({labelStars, providedStars, vanillaLegendary ? 1 : 0}), 0, 5), labelUnique || providedUnique};
    }

    inline float Width(const Mark& mark, float pitch) {
        return static_cast<float>(std::clamp(mark.stars, 0, 5) + (mark.unique ? 1 : 0)) * pitch;
    }
}
