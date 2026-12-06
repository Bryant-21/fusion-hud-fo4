#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace fusionhud::pipboy::core {
// Entries only fall off the back at capacity; there is no "seen" removal.
class NewItemTracker {
public:
    static constexpr std::size_t kCapacity = 100;

    void Acquired(std::uint32_t formID)
    {
        order_.erase(std::remove(order_.begin(), order_.end(), formID), order_.end());
        order_.insert(order_.begin(), formID);
        if (order_.size() > kCapacity) order_.resize(kCapacity);
    }

    std::vector<std::uint32_t> Recent(std::size_t n) const
    {
        const auto count = std::min(n, order_.size());
        return std::vector<std::uint32_t>(order_.begin(), order_.begin() + count);
    }

    void Clear() { order_.clear(); }
    std::size_t Size() const { return order_.size(); }
    std::vector<std::uint32_t> Encode() const { return order_; }

    // Takes a raw decoded record: dedups on first occurrence (the more recent) and caps at kCapacity.
    static NewItemTracker Decode(const std::vector<std::uint32_t>& formIDs)
    {
        NewItemTracker tracker;
        for (const auto formID : formIDs) {
            if (tracker.order_.size() >= kCapacity) break;
            if (std::find(tracker.order_.begin(), tracker.order_.end(), formID) != tracker.order_.end())
                continue;
            tracker.order_.push_back(formID);
        }
        return tracker;
    }

private:
    std::vector<std::uint32_t> order_;
};

constexpr int kDefaultNewItemCount = 20;
constexpr int kMinNewItemCount = 1;
constexpr int kMaxNewItemCount = 100;

constexpr std::uint32_t ClampNewItemCount(int value)
{
    if (value < kMinNewItemCount) value = kMinNewItemCount;
    if (value > kMaxNewItemCount) value = kMaxNewItemCount;
    return static_cast<std::uint32_t>(value);
}
}
