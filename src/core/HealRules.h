#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>

namespace fusionhud::heal {
    // A stimpak effect's magnitude is a percent of maximum health; a plain Health modifier restores points.
    inline float Restoration(float magnitude, float duration, bool stimpak, float maximumHealth) {
        const float amount = magnitude * std::max(duration, 1.0F) * (stimpak ? maximumHealth * 0.01F : 1.0F);
        return std::isfinite(amount) && amount > 0 ? amount : 0;
    }

    // What a heal in progress (`magnitude` points a second) has still to give.
    inline float Remaining(float magnitude, float duration, float elapsed) {
        const float amount = magnitude * std::max(duration - elapsed, 0.0F);
        return std::isfinite(amount) && amount > 0 ? amount : 0;
    }

    inline float PreviewGain(float healing, float current, float maximum) {
        return maximum > 0 ? std::clamp(healing, 0.0F, std::max(0.0F, maximum - current)) / maximum : 0.0F;
    }

    // [Heal] bPopup: 140 frames at 30 fps, in over its first 5, out over the last 15.
    inline constexpr float kPopupSeconds = 140.0F / 30;
    inline float PopupAlpha(float age) {
        if (!(age >= 0) || age >= kPopupSeconds) return 0;
        return std::min({1.0F, age / (5.0F / 30), (kPopupSeconds - age) / (15.0F / 30)});
    }

    // Radiation (0-1000) lowers the health that can be healed back.
    inline bool NeedsHealing(float current, float maximum, float rads) {
        return current > 0 && maximum > 0 && current + 0.01F < maximum * (1.0F - std::clamp(rads, 0.0F, 1000.0F) / 1000.0F);
    }

    // D-pad Right heals on its press. FO4's FavoritesManager opens Favorites on that quickkey's release, after
    // MenuControls' handlers and only for an event none of them stopped, so a release after a heal is stopped there.
    // The heal runs on the main thread after the press (Ran); a release that comes first is stopped, as it may heal.
    class QuickkeyRelease {
    public:
        void Pressed(bool queued) { state_ = queued ? kQueued : kNone; }
        void Ran(bool healed) {
            auto queued = kQueued;
            state_.compare_exchange_strong(queued, healed ? kHealed : kNone);
        }
        bool Stops() { return state_.exchange(kNone) != kNone; }
        // The press healed or may: the rest of it opens no favorites either ([Favorites] bHoldToSelect opens on a hold).
        bool Spent() const { return state_.load() != kNone; }

    private:
        enum State { kNone, kQueued, kHealed };
        std::atomic<State> state_{kNone};
    };
}
