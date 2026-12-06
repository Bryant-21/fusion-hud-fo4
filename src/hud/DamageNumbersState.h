#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace fusionhud::damage {
struct Point { float x, y, z; };
struct Entry {
    std::uint32_t id;
    int value;
    bool bonus;
    Point world;
    double started;
    bool resisted{};
};
// A Resistant damage number: the target's resistances absorbed at least half of the hit.
inline bool Resisted(float totalDamage, float healthDamage)
{
    return std::isfinite(totalDamage) && std::isfinite(healthDamage) && totalDamage > 0 && healthDamage <= totalDamage * 0.5F;
}
inline bool ValidHit(bool hasData, bool playerCaused, bool actorTarget, bool self,
    std::uint32_t flags, float healthDamage)
{
    constexpr auto prediction = (1U << 13) | (1U << 14);
    return hasData && playerCaused && actorTarget && !self && !(flags & prediction) &&
        std::isfinite(healthDamage) && healthDamage > 0;
}
class State {
public:
    bool Enabled() const { return enabled_; }
    std::uint64_t Generation() const { return generation_; }
    const std::vector<Entry>& Entries() const { return entries_; }
    void Clear() { ++generation_; entries_.clear(); }
    void Enable(bool value) { if (enabled_ != value) { Clear(); enabled_ = value; } }
    void Expire(double now) { std::erase_if(entries_, [now](const auto& hit) { return now - hit.started >= 2; }); }
    bool Push(std::uint64_t generation, double now, float value, bool bonus, Point world, bool resisted = false)
    {
        if (!enabled_ || generation != generation_ || !std::isfinite(value) || value <= 0 ||
            !std::isfinite(world.x) || !std::isfinite(world.y) || !std::isfinite(world.z)) return false;
        Expire(now);
        if (entries_.size() == 64) entries_.erase(entries_.begin());
        if (++sequence_ == 0) ++sequence_;
        const int rounded = static_cast<int>(std::clamp(std::round(double(value)), 1.0, 2147483647.0));
        entries_.push_back({sequence_, rounded, bonus, world, now, resisted && !bonus});
        return true;
    }
private:
    bool enabled_{};
    std::uint64_t generation_{};
    std::uint32_t sequence_{};
    std::vector<Entry> entries_;
};
}
