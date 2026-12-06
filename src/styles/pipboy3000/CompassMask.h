#pragma once
#include <array>

namespace fusionui::styles::pipboy3000 {
    // Original compass DDS luminance mask across the native 365/1024 UV window.
    inline constexpr std::array<unsigned char, 64> CompassOpacity{0, 2, 19, 37, 55, 75, 96, 115, 132, 150, 168, 185, 203, 221, 238, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 251, 233, 216, 198, 180, 163, 145, 128, 110, 90, 70, 49, 32, 14, 0, 0, 0, 0};
}
