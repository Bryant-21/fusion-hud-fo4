#pragma once

#include "workshop/core/BoundsRules.h"
#include <cstdint>
#include <functional>
#include <numbers>
#include <vector>

namespace fusionhud::workshop::modify {

struct Quaternion { float w{}, x{}, y{}, z{}; };
struct ViewAxes { Point forward, right; };

inline std::optional<ViewAxes> CameraAxes(Quaternion rotation)
{
    const double length = std::hypot(double(rotation.w), std::hypot(double(rotation.x),
        double(rotation.y), double(rotation.z)));
    if (!std::isfinite(length) || length < 0.00001) return std::nullopt;
    const float w = float(rotation.w / length), x = float(rotation.x / length);
    const float y = float(rotation.y / length), z = float(rotation.z / length);
    return ViewAxes{{2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x)},
        {1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y)}};
}

inline Point AdvanceCamera(Point position, const ViewAxes& axes, Point motion, float seconds, float speed)
{
    if (!Finite(position) || !Finite(axes.forward) || !Finite(axes.right) || !Finite(motion) ||
        !std::isfinite(seconds) || !std::isfinite(speed) || speed < 0) return position;
    Point direction{axes.right.x * motion.x + axes.forward.x * motion.y,
        axes.right.y * motion.x + axes.forward.y * motion.y,
        axes.right.z * motion.x + axes.forward.z * motion.y + motion.z};
    const float length = std::hypot(direction.x, direction.y, direction.z);
    const float distance = std::clamp(seconds, 0.0F, 0.1F) * speed / std::max(1.0F, length);
    return {position.x + direction.x * distance, position.y + direction.y * distance,
        position.z + direction.z * distance};
}

// FO4's LookHandler negates mouse Y but not stick Y, PlayerControls::ProcessLookInput flips both for
// bInvertYValues, and FreeCameraState::UpdateMovement subtracts the result from pitch (positive looks down).
inline float LookPitch(float pitch, float mouseY, float stickY, float seconds, bool invertY)
{
    const float look = -mouseY * 0.003F + stickY * std::min(seconds, 0.1F) * 2;
    const float limit = std::numbers::pi_v<float> / 2 - 0.001F;
    return std::clamp(pitch - (invertY ? -look : look), -limit, limit);
}

// `fast` after a press, repeat or release of the speed key.
inline bool FastAfter(bool fast, bool toggles, bool pressed, bool justPressed)
{
    return toggles ? fast != justPressed : pressed;
}

class Restoration {
    std::vector<std::function<void()>> actions;
public:
    void Add(std::function<void()> action) { actions.push_back(std::move(action)); }
    unsigned Restore() noexcept
    {
        auto pending = std::move(actions);
        actions.clear();
        unsigned failures{};
        for (auto it = pending.rbegin(); it != pending.rend(); ++it) {
            try { (*it)(); } catch (...) { ++failures; }
        }
        return failures;
    }
};

class CameraSession {
    std::uint32_t workshop{};
    std::uint64_t generation{};
public:
    std::uint64_t Begin(std::uint32_t id) { workshop = id; return ++generation; }
    std::uint64_t End() { workshop = 0; return ++generation; }
    bool Accepts(std::uint32_t id, std::uint64_t epoch) const
    {
        return workshop != 0 && workshop == id && generation == epoch;
    }
};

} // namespace fusionhud::workshop::modify
