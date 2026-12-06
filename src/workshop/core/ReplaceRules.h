#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string_view>

namespace fusionhud::workshop::modify {
// What the engine reports about a Replace target. Each refusal keeps a swap to what stock scrap undoes without loss
// (docs/re/workshop-replace.md §3): it destroys wires unrefunded and drops, stores or scraps whatever stands on the object.
struct ReplaceFacts {
    bool actor{}, workbench{}, sharedStorage{}, wired{}, stacked{};
    bool scrappable{true};
};

inline std::string_view ReplaceRefusal(const ReplaceFacts& facts)
{
    if (facts.actor) return "an actor";
    if (facts.workbench) return "the workbench";
    if (facts.sharedStorage) return "shared storage";
    if (facts.wired) return "wired";
    if (facts.stacked) return "has items on it";
    if (!facts.scrappable) return "cannot be scrapped";
    return {};
}

inline float YawError(float a, float b)
{
    const auto difference = std::remainder(a - b, 2 * std::numbers::pi_v<float>);
    return std::abs(difference);
}

enum class PinVerdict { Wait, Commit, Fail };

// The replacement's ghost is pinned onto the old object every frame, and stock placement may still move it
// (snapping, ground). It is placed only once it has held that spot, valid, for several frames in a row.
class PinTracker {
public:
    static constexpr int kSettledFrames = 3;
    static constexpr float kDistance = 2.0F, kYaw = 0.01F, kTimeout = 1.5F;
    PinVerdict Step(bool valid, float distance, float yaw, float seconds)
    {
        elapsed_ += seconds;
        settled_ = valid && distance <= kDistance && yaw <= kYaw ? settled_ + 1 : 0;
        if (settled_ >= kSettledFrames) return PinVerdict::Commit;
        return elapsed_ >= kTimeout ? PinVerdict::Fail : PinVerdict::Wait;
    }
private:
    float elapsed_{};
    int settled_{};
};

// Stock placement keeps a new ghost between twice its radius and fMaxPushAwayDistance from the eye, so the pinned
// eye stands that far back from it.
inline float PinDistance(float radius, float maxPush)
{
    const auto wanted = std::max(3 * radius, 64.0F);
    return maxPush > 0 ? std::min(wanted, maxPush) : wanted;
}
}
