#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <span>

namespace fusionhud::workshop::modify {

struct Point {
    float x{}, y{}, z{};
    float& operator[](int axis) { return axis == 0 ? x : axis == 1 ? y : z; }
    float operator[](int axis) const { return axis == 0 ? x : axis == 1 ? y : z; }
};

enum class VolumeShape { Box, Ellipsoid };

struct BuildVolume {
    Point center;
    Point radii;
    std::array<Point, 3> axes{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
    VolumeShape shape{VolumeShape::Box};
};

inline bool Finite(Point point)
{
    return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
}

inline bool Valid(const BuildVolume& volume, float inset = 0)
{
    if (!Finite(volume.center) || !Finite(volume.radii) || !std::isfinite(inset) || inset < 0) return false;
    for (int axis = 0; axis < 3; ++axis) {
        if (!Finite(volume.axes[axis]) || volume.radii[axis] <= inset) return false;
    }
    return true;
}

inline Point ToLocal(const BuildVolume& volume, Point world)
{
    const Point offset{world.x - volume.center.x, world.y - volume.center.y, world.z - volume.center.z};
    Point local;
    for (int axis = 0; axis < 3; ++axis) {
        const auto basis = volume.axes[axis];
        local[axis] = offset.x * basis.x + offset.y * basis.y + offset.z * basis.z;
    }
    return local;
}

inline Point ToWorld(const BuildVolume& volume, Point local)
{
    Point world = volume.center;
    for (int axis = 0; axis < 3; ++axis) {
        world.x += volume.axes[axis].x * local[axis];
        world.y += volume.axes[axis].y * local[axis];
        world.z += volume.axes[axis].z * local[axis];
    }
    return world;
}

inline bool Contains(const BuildVolume& volume, Point world)
{
    if (!Valid(volume) || !Finite(world)) return false;
    const auto local = ToLocal(volume, world);
    if (!Finite(local)) return false;
    if (volume.shape == VolumeShape::Box) {
        for (int axis = 0; axis < 3; ++axis) {
            if (std::abs(local[axis]) > volume.radii[axis]) return false;
        }
        return true;
    }
    return std::hypot(double(local.x) / volume.radii.x, double(local.y) / volume.radii.y,
        double(local.z) / volume.radii.z) <= 1.0;
}

inline std::optional<Point> ConstrainCamera(const BuildVolume& volume, Point requested, float inset = 1)
{
    if (!Valid(volume, inset) || !Finite(requested)) return std::nullopt;
    auto local = ToLocal(volume, requested);
    if (!Finite(local)) return std::nullopt;
    const Point radii{volume.radii.x - inset, volume.radii.y - inset, volume.radii.z - inset};
    if (volume.shape == VolumeShape::Box) {
        for (int axis = 0; axis < 3; ++axis) local[axis] = std::clamp(local[axis], -radii[axis], radii[axis]);
    } else {
        const double distance = std::hypot(double(local.x) / radii.x, double(local.y) / radii.y,
            double(local.z) / radii.z);
        if (distance > 1) {
            for (int axis = 0; axis < 3; ++axis) local[axis] = float(local[axis] / distance);
        }
    }
    const auto world = ToWorld(volume, local);
    return Finite(world) && Contains(volume, world) ? std::optional{world} : std::nullopt;
}

// The build camera may rise this far above the build volumes: Sanctuary's boxes end about 1000 units over the ground.
inline constexpr float kCameraHeadroom = 4096;

struct GroundArea { float minX{}, minY{}, maxX{}, maxY{}; };

// Where the build camera may fly: outdoors over the loaded cells, past which the ground has no objects or collision;
// indoors (no `loaded`) this far around the build area.
inline BuildVolume CameraRoom(std::span<const BuildVolume> volumes, std::optional<GroundArea> loaded)
{
    constexpr float kEdge = 256, kAround = 4096;
    constexpr float infinity = std::numeric_limits<float>::infinity();
    Point low{infinity, infinity, infinity}, high{-infinity, -infinity, -infinity};
    for (const auto& volume : volumes) {
        for (int world = 0; world < 3; ++world) {
            float reach{};
            for (int axis = 0; axis < 3; ++axis) reach += std::abs(volume.axes[axis][world]) * volume.radii[axis];
            low[world] = std::min(low[world], volume.center[world] - reach);
            high[world] = std::max(high[world], volume.center[world] + reach);
        }
    }
    const auto ground = loaded ? GroundArea{loaded->minX + kEdge, loaded->minY + kEdge, loaded->maxX - kEdge, loaded->maxY - kEdge}
                               : GroundArea{low.x - kAround, low.y - kAround, high.x + kAround, high.y + kAround};
    high.z += kCameraHeadroom;
    return {{(ground.minX + ground.maxX) / 2, (ground.minY + ground.maxY) / 2, (low.z + high.z) / 2},
        {(ground.maxX - ground.minX) / 2, (ground.maxY - ground.minY) / 2, (high.z - low.z) / 2}};
}

// A workshop's build area is all its linked primitives together (Sanctuary has five boxes).
inline bool Contains(std::span<const BuildVolume> volumes, Point world)
{
    return std::ranges::any_of(volumes, [&](const BuildVolume& volume) { return Contains(volume, world); });
}

inline std::optional<Point> ConstrainCamera(std::span<const BuildVolume> volumes, Point requested, float inset = 1)
{
    std::optional<Point> nearest;
    double best = std::numeric_limits<double>::infinity();
    for (const auto& volume : volumes) {
        const auto point = ConstrainCamera(volume, requested, inset);
        if (!point) continue;
        const double distance = std::hypot(double(point->x) - requested.x, double(point->y) - requested.y,
            double(point->z) - requested.z);
        if (distance < best) { best = distance; nearest = point; }
    }
    return nearest;
}

} // namespace fusionhud::workshop::modify
