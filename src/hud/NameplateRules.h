#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

namespace fusionhud::nameplates {
enum class Standing { Enemy, Ally, Neutral };

struct Options {
    bool enemies{}, allies{}, neutrals{}, expandedPanel{true};
    bool customTeamColor{};
    std::uint32_t teamColor{0x5EDBFF};
    bool Enabled() const { return enemies || allies || neutrals; }
    bool Shows(Standing standing) const
    {
        return standing == Standing::Enemy ? enemies : standing == Standing::Ally ? allies : neutrals;
    }
    std::optional<std::uint32_t> ColorFor(Standing standing, bool inTeam) const
    {
        if (customTeamColor && inTeam && standing == Standing::Ally) return teamColor;
        return std::nullopt;
    }
};

inline Standing Classify(bool hostile, bool ally)
{
    return hostile ? Standing::Enemy : ally ? Standing::Ally : Standing::Neutral;
}

inline float AnchorHeight(float upperBound)
{
    return std::max(0.0F, upperBound);
}

inline float PlateScale(float distance)
{
    const auto nearby = .55F + .45F*std::clamp(distance/256.0F, 0.0F, 1.0F);
    return std::min(nearby, std::clamp(1.0F-distance/6000.0F, .55F, 1.0F));
}

inline std::optional<float> HealthFraction(float current, float maximum)
{
    if (!std::isfinite(current) || !std::isfinite(maximum) || maximum <= 0) return std::nullopt;
    return std::clamp(current / maximum, 0.0F, 1.0F);
}
}
