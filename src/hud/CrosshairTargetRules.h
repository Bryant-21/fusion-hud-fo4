#pragma once
#include <array>
#include <cmath>
#include <optional>

namespace fusionhud::crosshair {
struct Vec { float x, y, z; };
struct Screen { float x, y; };
struct Body { Vec base; float radius, height; };

// The bounding sphere is much wider than the body, so only part of its radius counts sideways.
inline std::optional<Body> BodyFromSphere(Vec position, Vec center, float radius)
{
    const float top = center.z + radius;
    if (!std::isfinite(top) || !(radius > 0) || !(top > position.z)) return std::nullopt;
    return Body{position, radius * 0.4F, top - position.z};
}

// Corners: feet left, feet right, head right, head left.
inline std::optional<std::array<Vec, 4>> Outline(const Body& body, Vec eye)
{
    const float dx = body.base.x - eye.x, dy = body.base.y - eye.y;
    const float length = std::hypot(dx, dy);
    if (!std::isfinite(length) || length < 1.0F) return std::nullopt;
    const float rx = -dy / length * body.radius, ry = dx / length * body.radius;
    const auto& b = body.base;
    const float top = b.z + body.height;
    return std::array<Vec, 4>{{{b.x - rx, b.y - ry, b.z}, {b.x + rx, b.y + ry, b.z},
                               {b.x + rx, b.y + ry, top}, {b.x - rx, b.y - ry, top}}};
}

inline bool CoversCenter(const std::array<Screen, 4>& corners)
{
    float winding = 0;
    for (std::size_t i = 0; i < corners.size(); ++i) {
        const auto& a = corners[i];
        const auto& b = corners[(i + 1) % corners.size()];
        const float cross = (b.x - a.x) * (0.5F - a.y) - (b.y - a.y) * (0.5F - a.x);
        if (!std::isfinite(cross)) return false;
        if (cross == 0) continue;
        if (winding == 0) winding = cross;
        else if ((cross > 0) != (winding > 0)) return false;
    }
    return winding != 0;
}
}
