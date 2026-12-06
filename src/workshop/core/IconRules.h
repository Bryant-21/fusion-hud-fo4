#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fusionhud::workshop::icons {
inline constexpr int kIconSize = 128;
inline constexpr int kIconFit = 112;

// Bump when the camera, lighting or composition changes so existing installs bake again.
inline constexpr int kIconBakeVersion = 1;

// One folder per plugin under Data/Textures. The model path's hash in the name makes a mod that swaps the mesh
// bake a new picture instead of reusing the old one.
inline std::string BakedIconTexture(std::string_view plugin, std::uint32_t object, std::string_view model)
{
    std::uint32_t hash = 2166136261U;
    for (const unsigned char c : model)
        hash = (hash ^ static_cast<unsigned char>(c == '/' ? '\\' : std::tolower(c))) * 16777619U;
    return std::format("textures\\b21\\fusionhud\\workshopicons\\v{}\\{}\\{:06x}_{:08x}.dds",
        kIconBakeVersion, plugin, object, hash);
}

struct PixelView {
    const std::uint8_t* data{};
    std::size_t pitch{};
    int width{}, height{};
    bool bgra{};
    std::array<float, 3> Rgb(int x, int y) const
    {
        const auto* pixel = data + std::size_t(y) * pitch + std::size_t(x) * 4;
        const float first = pixel[0], second = pixel[1], third = pixel[2];
        return bgra ? std::array{third, second, first} : std::array{first, second, third};
    }
};

namespace detail {
// Source pixel k covers [offset + k * scale, offset + (k + 1) * scale) of the destination; with scale <= 1 that
// touches at most two destination pixels.
struct Span { int first; float firstWeight, secondWeight; };
inline std::vector<Span> Spans(int count, float scale, int offset)
{
    std::vector<Span> spans(count);
    for (int k = 0; k < count; ++k) {
        const float start = offset + k * scale, end = start + scale;
        const int first = static_cast<int>(std::floor(start));
        const float split = std::min(end, first + 1.0F);
        spans[k] = {first, split - start, end - split};
    }
    return spans;
}
}

// The same view rendered over black and over white: black holds the colour premultiplied by coverage and
// white - black is 1 - coverage, so antialiased and translucent edges keep their alpha.
inline std::optional<std::vector<std::uint8_t>> ComposeIcon(const PixelView& black, const PixelView& white)
{
    if (black.width != white.width || black.height != white.height || black.width <= 0 || black.height <= 0)
        return std::nullopt;
    const int width = black.width, height = black.height;
    std::vector<float> coverage(std::size_t(width) * height);
    int left = width, top = height, right = -1, bottom = -1;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const auto b = black.Rgb(x, y), w = white.Rgb(x, y);
            const float alpha = std::clamp(1.0F - (w[0] - b[0] + w[1] - b[1] + w[2] - b[2]) / (3.0F * 255.0F), 0.0F, 1.0F);
            coverage[std::size_t(y) * width + x] = alpha;
            if (alpha > 8.0F / 255.0F) {
                left = std::min(left, x); right = std::max(right, x);
                top = std::min(top, y); bottom = std::max(bottom, y);
            }
        }
    if (right < 0) return std::nullopt;
    const int croppedWidth = right - left + 1, croppedHeight = bottom - top + 1;
    const float scale = std::min(1.0F, static_cast<float>(kIconFit) / std::max(croppedWidth, croppedHeight));
    const auto columns = detail::Spans(croppedWidth, scale,
        static_cast<int>(std::floor((kIconSize - croppedWidth * scale) / 2)));
    const auto rows = detail::Spans(croppedHeight, scale,
        static_cast<int>(std::floor((kIconSize - croppedHeight * scale) / 2)));
    std::vector<std::array<float, 4>> sum(std::size_t(kIconSize) * kIconSize);
    const auto add = [&](int x, int y, float weight, const std::array<float, 3>& colour, float alpha) {
        if (weight <= 0 || x < 0 || y < 0 || x >= kIconSize || y >= kIconSize) return;
        auto& target = sum[std::size_t(y) * kIconSize + x];
        for (int c = 0; c < 3; ++c) target[c] += colour[c] * weight;
        target[3] += alpha * 255.0F * weight;
    };
    for (int y = top; y <= bottom; ++y) {
        const auto& row = rows[y - top];
        for (int x = left; x <= right; ++x) {
            const float alpha = coverage[std::size_t(y) * width + x];
            if (alpha <= 0) continue;
            const auto& column = columns[x - left];
            const auto colour = black.Rgb(x, y);
            add(column.first, row.first, column.firstWeight * row.firstWeight, colour, alpha);
            add(column.first + 1, row.first, column.secondWeight * row.firstWeight, colour, alpha);
            add(column.first, row.first + 1, column.firstWeight * row.secondWeight, colour, alpha);
            add(column.first + 1, row.first + 1, column.secondWeight * row.secondWeight, colour, alpha);
        }
    }
    std::vector<std::uint8_t> icon(sum.size() * 4);
    for (std::size_t i = 0; i < sum.size(); ++i) {
        const float alpha = std::min(sum[i][3], 255.0F);
        icon[i * 4 + 3] = static_cast<std::uint8_t>(std::lround(alpha));
        if (alpha <= 0) continue;
        for (int c = 0; c < 3; ++c)
            icon[i * 4 + c] = static_cast<std::uint8_t>(std::lround(std::clamp(sum[i][c] * 255.0F / sum[i][3], 0.0F, 255.0F)));
    }
    return icon;
}

// Uncompressed BGRA with a full mip chain, since Scaleform draws thumbnails smaller than they are stored.
// Mips average premultiplied colour so transparent neighbours do not darken edges.
inline std::vector<std::uint8_t> IconDds(std::span<const std::uint8_t> rgba, int size = kIconSize)
{
    std::vector<std::vector<std::uint8_t>> levels{{rgba.begin(), rgba.end()}};
    for (int side = size / 2; side >= 1; side /= 2) {
        const auto& source = levels.back();
        const int sourceSide = side * 2;
        std::vector<std::uint8_t> level(std::size_t(side) * side * 4);
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x) {
                std::array<float, 4> total{};
                for (int dy = 0; dy < 2; ++dy)
                    for (int dx = 0; dx < 2; ++dx) {
                        const auto* pixel = &source[(std::size_t(y * 2 + dy) * sourceSide + x * 2 + dx) * 4];
                        for (int c = 0; c < 3; ++c) total[c] += pixel[c] * pixel[3];
                        total[3] += pixel[3];
                    }
                auto* pixel = &level[(std::size_t(y) * side + x) * 4];
                pixel[3] = static_cast<std::uint8_t>(std::lround(total[3] / 4));
                for (int c = 0; c < 3; ++c)
                    pixel[c] = total[3] > 0 ? static_cast<std::uint8_t>(std::lround(std::min(total[c] / total[3], 255.0F))) : 0;
            }
        levels.push_back(std::move(level));
    }
    std::vector<std::uint8_t> dds{'D', 'D', 'S', ' '};
    const auto word = [&](std::uint32_t value) {
        for (int i = 0; i < 4; ++i) dds.push_back(static_cast<std::uint8_t>(value >> (i * 8)));
    };
    // DDS_HEADER: caps, height, width, pitch, pixel format and mip count; legacy A8R8G8B8 pixel format.
    word(124); word(0x2100F); word(size); word(size); word(size * 4); word(0); word(static_cast<std::uint32_t>(levels.size()));
    for (int i = 0; i < 11; ++i) word(0);
    word(32); word(0x41); word(0); word(32); word(0x00FF0000); word(0x0000FF00); word(0x000000FF); word(0xFF000000);
    word(0x401008); word(0); word(0); word(0); word(0);
    for (const auto& level : levels)
        for (std::size_t i = 0; i < level.size(); i += 4) {
            dds.push_back(level[i + 2]); dds.push_back(level[i + 1]); dds.push_back(level[i]); dds.push_back(level[i + 3]);
        }
    return dds;
}
}
