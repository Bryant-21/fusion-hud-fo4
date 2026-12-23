#pragma once
#include "fusionui/screens/IconRun.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

// Run icons as merged outlines, for Scaleform. GFx anti-aliases the edges of every path, so runs drawn as touching
// rectangles let the background through between them at any scale that puts an edge inside a pixel.
namespace fusionhud::iconoutlines {
    inline constexpr int kLevels = 8;  // icons::kListAlphaLevels

    using Loop = std::vector<std::pair<int, int>>;  // corners on the run grid; holes wind the other way

    struct Fill {
        std::uint32_t color = 0;  // 0xFFRRGGBB, 0 the caller's ink
        float alpha = 1;
        std::vector<Loop> loops;
        bool operator==(const Fill&) const = default;
    };

    template <class Inside>
    std::vector<Loop> Trace(int grid, Inside inside) {
        static constexpr std::array<std::pair<int, int>, 4> kStep{{{1, 0}, {0, 1}, {-1, 0}, {0, -1}}};
        const int side = grid + 1;
        // Per grid corner, a bit for each direction an edge leaves it, the filled cell on the edge's right.
        std::vector<std::uint8_t> leaving(static_cast<std::size_t>(side) * side);
        const auto at = [&](int x, int y) -> std::uint8_t& { return leaving[static_cast<std::size_t>(y) * side + x]; };
        for (int y = 0; y < grid; ++y)
            for (int x = 0; x < grid; ++x) {
                if (!inside(x, y)) continue;
                if (!inside(x, y - 1)) at(x, y) |= 1;
                if (!inside(x + 1, y)) at(x + 1, y) |= 2;
                if (!inside(x, y + 1)) at(x + 1, y + 1) |= 4;
                if (!inside(x - 1, y)) at(x, y + 1) |= 8;
            }
        std::vector<Loop> loops;
        for (int startY = 0; startY < side; ++startY)
            for (int startX = 0; startX < side; ++startX) {
                if (!(at(startX, startY) & 1)) continue;
                Loop loop;
                int x = startX, y = startY, direction = 0, previous = -1;
                do {
                    // The first edge stays until the end: meeting it again closes the loop.
                    if (!loop.empty()) at(x, y) &= static_cast<std::uint8_t>(~(1 << direction));
                    if (direction != previous) loop.emplace_back(x, y);
                    previous = direction;
                    x += kStep[direction].first;
                    y += kStep[direction].second;
                    // Right first: cells that only touch at a corner stay apart.
                    for (const int turn : {1, 0, 3})
                        if (at(x, y) >> (direction + turn) % 4 & 1) {
                            direction = (direction + turn) % 4;
                            break;
                        }
                } while (x != startX || y != startY || direction != 0);
                at(startX, startY) &= static_cast<std::uint8_t>(~1);
                loops.push_back(std::move(loop));
            }
        return loops;
    }

    // Each colour's alpha steps lie over one another, every step filling all cells at least that opaque: under an edge
    // between two steps is the lower step, not the background. A fill's alpha brings the ones below it up to its step.
    inline std::vector<Fill> Outlines(std::span<const fusionui::screens::hud::IconRun> runs, int grid) {
        std::vector<Fill> fills;
        for (std::size_t start = 0, end; start < runs.size(); start = end) {
            for (end = start + 1; end < runs.size() && runs[end].color == runs[start].color; ++end) {}
            std::vector<int> level(static_cast<std::size_t>(grid) * grid);
            for (const auto& run : runs.subspan(start, end - start)) {
                if (run.y < 0 || run.y >= grid) continue;
                const int step = (std::clamp(run.alpha, 0, 255) * kLevels + 127) / 255;
                for (int x = std::max(run.x, 0); x < std::min(run.x + run.length, grid); ++x) {
                    auto& cell = level[static_cast<std::size_t>(run.y) * grid + x];
                    cell = std::max(cell, step);
                }
            }
            int below = 0;
            for (int step = 1; step <= kLevels; ++step) {
                if (std::ranges::find(level, step) == level.end()) continue;
                fills.push_back({runs[start].color, static_cast<float>(step - below) / static_cast<float>(kLevels - below),
                                 Trace(grid, [&](int x, int y) {
                                     return x >= 0 && y >= 0 && x < grid && y < grid && level[static_cast<std::size_t>(y) * grid + x] >= step;
                                 })});
                below = step;
            }
        }
        return fills;
    }
}
