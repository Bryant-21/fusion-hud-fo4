#pragma once
#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace fusionhud::skyrim {
struct Point {
    float x{}, y{};
};

// The AVIF grid climbs from the root, so a larger source y is higher on screen.
inline std::vector<Point> Fit(const std::vector<Point>& source, float x, float y, float width, float height)
{
    if (source.empty()) return {};
    constexpr float big = std::numeric_limits<float>::max();
    float minX = big, minY = big, maxX = -big, maxY = -big;
    for (const auto& p : source) {
        minX = std::min(minX, p.x), maxX = std::max(maxX, p.x);
        minY = std::min(minY, p.y), maxY = std::max(maxY, p.y);
    }
    const float scale = std::min(width / std::max(maxX - minX, 1e-3F), height / std::max(maxY - minY, 1e-3F));
    const float midX = (minX + maxX) / 2, midY = (minY + maxY) / 2;
    std::vector<Point> placed;
    for (const auto& p : source) placed.push_back({x + width / 2 + (p.x - midX) * scale, y + height / 2 - (p.y - midY) * scale});
    return placed;
}

// The star a step in screen direction (dx, dy) lands on: the nearest one ahead, favouring those straight ahead.
// `skip` (the root) is never a target. Returns `from` when nothing is ahead.
inline int Step(const std::vector<Point>& at, int from, float dx, float dy, int skip)
{
    if (from < 0 || from >= static_cast<int>(at.size())) return from;
    int best = from;
    float bestScore = std::numeric_limits<float>::max();
    for (int i = 0; i < static_cast<int>(at.size()); ++i) {
        if (i == from || i == skip) continue;
        const float vx = at[static_cast<std::size_t>(i)].x - at[static_cast<std::size_t>(from)].x;
        const float vy = at[static_cast<std::size_t>(i)].y - at[static_cast<std::size_t>(from)].y;
        const float along = vx * dx + vy * dy;
        if (along <= 0.5F) continue;
        const float score = along + 2 * std::abs(vx * dy - vy * dx);
        if (score < bestScore) bestScore = score, best = i;
    }
    return best;
}
}
