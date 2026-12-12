#pragma once
// FO4 crafts and scraps one at a time, so a run repeats the stock step: the player confirms the first, and each later
// step reopens the stock confirm and answers it.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <span>

namespace fusionhud::inspect::quantity {
    inline constexpr int kMaxCraftable = 255;
    inline constexpr int kScrapThreshold = 5;  // SCRAP_ITEM_COUNT_THRESHOLD

    // A requirement row as FO4's RequirementListEntry carries it: accountedFor (all the player holds) / requiredCount,
    // or a perk row with hasPerk.
    struct Requirement {
        double have{}, need{};
        bool perk{}, hasPerk{true};
    };
    inline int Craftable(std::span<const Requirement> rows) {
        if (rows.empty()) return 0;
        int most = kMaxCraftable;
        for (const auto& row : rows) {
            if (row.perk) {
                if (!row.hasPerk) return 0;
                continue;
            }
            if (row.need <= 0) continue;
            most = std::min(most, static_cast<int>(std::floor(std::max(row.have, 0.0) / row.need)));
        }
        return std::max(most, 0);
    }
    inline bool Free(std::span<const Requirement> rows) {
        return std::ranges::none_of(rows, [](const Requirement& row) { return row.perk ? !row.hasPerk : row.need > 0; });
    }
    inline bool AsksCraft(int craftable) { return craftable > 1; }
    inline bool AsksScrap(int count) { return count > kScrapThreshold; }
    // The picker opens at one for a craft and at the whole stack for a scrap, as openQuantityModal does.
    inline int StartValue(bool scrap, int maximum) { return scrap ? std::max(maximum, 1) : 1; }

    struct Runner {
        using Clock = std::chrono::steady_clock;
        // A step that opens no confirm in half a second was refused. In time, not frames: at a high frame rate a frame
        // count ran out before the confirm, at a low one it waited long enough to take a confirm the player opened.
        static constexpr auto kIdle = std::chrono::milliseconds(500);
        int total{}, done{};
        bool waiting{}, seen{}, accepted{};
        Clock::time_point since{};
        bool quick{};  // a single free build: its confirm is answered too

        void Start(int steps) { *this = {.total = std::max(steps, 0)}; }
        void StartQuick(Clock::time_point now) { *this = {.total = 1, .waiting = true, .since = now, .quick = true}; }
        void Stop() { *this = {}; }
        bool Active() const { return total > 0; }
        bool First() const { return done == 0; }
        bool AutoAnswer() const { return Active() && (quick || !First()) && waiting && !accepted; }
        void Accepted() { accepted = true; }
        void Seen() { seen = true; }

        template <class Valid>
        bool Frame(bool confirmOpen, Clock::time_point now, Valid&& valid) {
            if (!Active()) return false;
            if (waiting) {
                if (confirmOpen) {
                    seen = true;
                    return false;
                }
                if (!seen) {
                    if (now - since > kIdle) Stop();
                    return false;
                }
                const bool stepDone = accepted;
                waiting = seen = accepted = false;
                if (!stepDone || ++done >= total) {
                    Stop();
                    return false;
                }
            }
            if (confirmOpen) return false;
            if (!valid()) {
                Stop();
                return false;
            }
            waiting = true;
            since = now;
            return true;
        }
    };
}
