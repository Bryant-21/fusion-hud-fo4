#pragma once
#include <string_view>

namespace fusionhud::conditionfill {
    // [WeaponCondition] sDirection, [PipboyList] sConditionDirection: the end a condition bar fills from.
    enum class End { Auto, Left, Right };
    inline End Parse(std::string_view text) { return text == "left" ? End::Left : text == "right" ? End::Right : End::Auto; }
    // Whether a bar that fills from the right when `fromRight` is mirrored; `automatic` is the answer without a choice.
    inline bool Reversed(End end, bool fromRight, bool automatic) { return end == End::Auto ? automatic : (end == End::Right) != fromRight; }
}
