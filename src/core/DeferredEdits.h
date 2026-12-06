#pragma once

#include <atomic>
#include <functional>
#include <mutex>
#include <utility>
#include <vector>

namespace fusionhud::core {
    // An edit posted while they run waits for the next Apply.
    template <class Target>
    class DeferredEdits {
    public:
        void Post(std::function<void(Target&)> edit) {
            std::scoped_lock guard(lock_);
            edits_.push_back(std::move(edit));
            any_.store(true, std::memory_order_release);
        }

        void Apply(Target& target) {
            if (!any_.load(std::memory_order_acquire)) return;
            std::vector<std::function<void(Target&)>> edits;
            {
                std::scoped_lock guard(lock_);
                edits.swap(edits_);
                any_.store(false, std::memory_order_relaxed);
            }
            for (auto& edit : edits) edit(target);
        }

    private:
        std::mutex lock_;
        std::vector<std::function<void(Target&)>> edits_;
        std::atomic<bool> any_{};
    };
}
