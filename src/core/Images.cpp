#include "core/Images.h"

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_GIF
#ifdef _MSC_VER
#pragma warning(push, 0)
#pragma warning(disable : 4505)
#endif
#include <stb_image.h>
#ifdef _MSC_VER
#pragma warning(pop)
#endif

#include <climits>

namespace fusionhud::images {
    std::optional<Rgba> Decode(std::span<const std::uint8_t> file) {
        if (file.size() >= 4 && file[0] == 'D' && file[1] == 'D' && file[2] == 'S' && file[3] == ' ') return DecodeDds(file);
        if (file.empty() || file.size() > INT_MAX) return std::nullopt;
        int width = 0, height = 0, channels = 0;
        auto* pixels = stbi_load_from_memory(file.data(), static_cast<int>(file.size()), &width, &height, &channels, 4);
        if (!pixels) return std::nullopt;
        Rgba image{width, height, std::vector<std::uint8_t>(pixels, pixels + static_cast<std::size_t>(width) * height * 4)};
        stbi_image_free(pixels);
        return image;
    }
}
