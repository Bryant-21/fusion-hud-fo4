#pragma once
#include <cmath>
#include <optional>
#include <string_view>

namespace fusionhud::pipboy::core {
struct MapPoint {
    double x{}, y{};
};
// The map's corners in world units, from the Pip-Boy's DataObj (WorldMapNWCorner ... / LocalMapNWCorner ...).
struct MapCorners {
    MapPoint nw, ne, sw;
};
struct MapMargins {
    double left{}, right{}, top{}, bottom{};
};
struct MapEllipse {
    double x{}, y{}, rx{}, ry{};
    bool operator==(const MapEllipse&) const = default;
};

// The world map textures' margins: FO4's own, Far Harbor's and Nuka-World's.
inline MapMargins WorldMapMargins(std::string_view texture)
{
    if (texture == "DLC03\\Interface\\Map\\MapFarHarbor.dds") return {0.00920067, 0.03374173, 0.02515624, 0.00958931};
    if (texture == "DLC04\\Interface\\Map\\NukaWorldMap.DDS") return {-0.045, -0.095, 0.0005, -0.155};
    return {0.02685546875, 0.0283203125, 0.02685546875, 0.0283203125};
}

// The world map is axis-aligned (north up); the local map projects onto its corner vectors.
inline std::optional<MapEllipse> PlaceOnMap(const MapCorners& corners, const MapMargins& margins, bool local, double width, double height,
                                            MapPoint center, double radius)
{
    const auto ax = corners.ne.x - corners.nw.x, ay = corners.ne.y - corners.nw.y;
    const auto bx = corners.sw.x - corners.nw.x, by = corners.sw.y - corners.nw.y;
    const auto widthSq = ax * ax + ay * ay, heightSq = bx * bx + by * by;
    if (widthSq <= 0 || heightSq <= 0) return std::nullopt;
    const auto sx = width * (1 - margins.left - margins.right), sy = height * (1 - margins.top - margins.bottom);
    const auto dx = center.x - corners.nw.x, dy = center.y - corners.nw.y;
    const auto u = local ? (dx * ax + dy * ay) / widthSq : dx / std::sqrt(widthSq);
    const auto v = local ? (dx * bx + dy * by) / heightSq : -dy / std::sqrt(heightSq);
    return MapEllipse{width * margins.left + u * sx, height * margins.top + v * sy, radius * sx / std::sqrt(widthSq),
                      radius * sy / std::sqrt(heightSq)};
}
}
