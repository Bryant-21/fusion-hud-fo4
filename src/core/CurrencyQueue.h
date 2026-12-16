#pragma once
// HUDCurrencyUpdatesWidget's queue: a currency's changes within 0.2 s fold into one, spending and refunds show nothing,
// and a gain that continues the queued one extends it.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <vector>

namespace fusionhud::currency {
    struct Award {
        std::string icon;
        std::uint32_t before{}, after{}, sequence{};
        float elapsed{};
        const void* appear{};     // RE::BGSSoundDescriptorForm* played as it shows, or null
        const void* disappear{};
        bool separate{};  // a Grant: nothing folds into it, nor it into another
    };

    inline constexpr float kSettle = 0.2F, kLife = 2.3F;

    class Queue {
    public:
        // A popup of its own, never folded into another (a pack opened: the total starts again).
        void Grant(const Award& award) {
            if (award.after <= award.before) return;
            auto fresh = Fresh(award);
            fresh.separate = true;
            pending_.push_back(fresh);
        }

        void Change(const Award& award) {
            if (award.before == award.after) return;
            const auto found = std::ranges::find_if(pending_, [&](const Award& queued) { return !queued.separate && queued.icon == award.icon; });
            if (found == pending_.end()) pending_.push_back(Fresh(award));
            else { found->after = award.after; found->elapsed = 0; }
        }

        std::optional<Award> Advance(float seconds, bool visible) {
            if (!visible) return {};
            if (!std::isfinite(seconds) || seconds < 0) return active_;
            seconds = std::min(seconds, 0.1F);
            for (auto& entry : pending_) entry.elapsed += seconds;
            for (auto it = pending_.begin(); it != pending_.end();) {
                if (it->elapsed < kSettle) { ++it; continue; }
                if (it->after > it->before) {
                    it->elapsed = 0;
                    if (!it->separate && !ready_.empty() && !ready_.back().separate && ready_.back().icon == it->icon &&
                        ready_.back().after == it->before)
                        ready_.back().after = it->after;
                    else ready_.push_back(*it);
                }
                it = pending_.erase(it);
            }
            if (active_) {
                active_->elapsed += seconds;
                if (active_->elapsed >= kLife) active_.reset();
            }
            if (!active_ && !ready_.empty()) {
                active_ = ready_.front();
                ready_.pop_front();
                active_->sequence = ++sequence_;
            }
            return active_;
        }

        void Clear() { pending_.clear(); ready_.clear(); active_.reset(); }

    private:
        static Award Fresh(Award award) {
            award.elapsed = 0;
            award.sequence = 0;
            return award;
        }

        std::vector<Award> pending_;
        std::deque<Award> ready_;
        std::optional<Award> active_;
        std::uint32_t sequence_{};
    };
}
