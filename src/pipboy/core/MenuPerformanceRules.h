#pragma once
#include <cstdint>
#include <mutex>
#include <set>
#include <utility>

namespace fusionhud::pipboy::core {
enum class Rebuild { kItemCards, kComparison };

struct PendingSections {
    std::set<std::uint32_t> itemCards;
    std::set<std::uint32_t> comparisons;
};

// Open() flips the state under the same lock Defer() reads, so a rebuild racing the open is never lost.
class DeferredSections {
public:
    bool Defer(Rebuild rebuild, std::uint32_t section)
    {
        std::lock_guard lock(mutex_);
        if (open_) return false;
        (rebuild == Rebuild::kItemCards ? pending_.itemCards : pending_.comparisons).insert(section);
        return true;
    }

    // An item-card rebuild recomputes its section's comparison info itself.
    PendingSections Open()
    {
        std::lock_guard lock(mutex_);
        open_ = true;
        auto pending = std::exchange(pending_, {});
        for (const auto section : pending.itemCards) pending.comparisons.erase(section);
        return pending;
    }

    void Close()
    {
        std::lock_guard lock(mutex_);
        open_ = false;
    }

private:
    std::mutex mutex_;
    bool open_{};
    PendingSections pending_;
};
}
