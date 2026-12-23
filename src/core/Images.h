#pragma once
// stb stays private to Images.cpp: FusionFramework.dll and the preview have their own copy.

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace fusionhud::images {
    struct Rgba {
        int width = 0, height = 0;
        std::vector<std::uint8_t> pixels;
    };

    std::optional<Rgba> Decode(std::span<const std::uint8_t> file);
    std::optional<Rgba> DecodeDds(std::span<const std::uint8_t> file);
    std::optional<Rgba> DecodeDdsRegion(std::span<const std::uint8_t> file, unsigned x, unsigned y, unsigned w, unsigned h);
}
