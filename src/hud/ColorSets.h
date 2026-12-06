#pragma once
#include "core/IconTint.h"

#include <string>
#include <string_view>
#include <vector>

namespace fusionhud::colorsets {
    inline constexpr std::string_view kFolder = "Data/F4SE/Plugins/FusionHUD/ColorSets", kDefaultName = "Default";

    struct ColorSet {
        icontint::Palette palette = icontint::kDefault;
        std::vector<std::string> problems;
    };
    ColorSet Parse(std::string_view toml);
}
