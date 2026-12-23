#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>

// A hit on the player flashes the screen edge on the attacker's side.
namespace fusionhud::edgeflash {
enum Edge : std::uint8_t { kTop = 1, kRight = 2, kBottom = 4, kLeft = 8 };
inline constexpr float kSeconds = 0.6F;
inline constexpr float kRise = 0.08F;

// The 45-degree boundaries light both neighbours.
inline std::uint8_t Edges(float bearing)
{
    float a = std::fmod(bearing, 360.0F);
    if (a < 0) a += 360.0F;
    std::uint8_t edges = 0;
    if (a <= 45 || a >= 315) edges |= kTop;
    if (a >= 45 && a <= 135) edges |= kRight;
    if (a >= 135 && a <= 225) edges |= kBottom;
    if (a >= 225 && a <= 315) edges |= kLeft;
    return edges;
}

// `heading` is the view's yaw (fusionhud::ViewYaw), so the flash is on the attacker's side of the screen: radians
// clockwise from +Y.
inline float Bearing(float fromX, float fromY, float heading, float toX, float toY)
{
    const float world = std::atan2(toX - fromX, toY - fromY);
    return std::fmod((world - heading) * 180.0F / std::numbers::pi_v<float> + 720.0F, 360.0F);
}

constexpr float Strength(float age)
{
    if (age < 0 || age >= kSeconds) return 0;
    return age < kRise ? age / kRise : 1 - (age - kRise) / (kSeconds - kRise);
}

class Flash {
public:
    void Hit(double now, std::uint8_t edges)
    {
        for (std::size_t i = 0; i < hits_.size(); ++i)
            if (edges & (1u << i)) hits_[i] = now;
    }
    // Top, right, bottom, left.
    std::array<float, 4> At(double now) const
    {
        std::array<float, 4> strength{};
        for (std::size_t i = 0; i < hits_.size(); ++i) strength[i] = Strength(static_cast<float>(now - hits_[i]));
        return strength;
    }

private:
    std::array<double, 4> hits_{-1e9, -1e9, -1e9, -1e9};
};
}
