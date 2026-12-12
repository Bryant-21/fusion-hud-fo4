#pragma once
// Rendered item icons kept between frames: a few full renders (~130 KB each) and many list-grid copies (~9 KB each).
// Lists read their rows again when a render finishes and ask for every row's render, so a key whose list copy is kept
// never queues again for a list: a list longer than the full renders kept looped render -> re-read -> render forever.
// Only a larger grid's miss (the Favorites wheel's 128 grid) asks for a fresh full render.
#include "fusionframework/icons/Cache.h"

#include <deque>
#include <mutex>
#include <string>
#include <unordered_set>

namespace fusionhud::itemicons {
    // The front is worked from a copy with the lock free, and stays queued so no row queues it again. Only the stepping
    // thread may remove entries. True: that was the last one.
    template <class Request, class Work, class Popped>
    bool StepFront(std::mutex& mutex, std::deque<Request>& queue, Work&& work, Popped&& popped) {
        std::unique_lock lock(mutex);
        if (queue.empty()) return false;
        const Request request = queue.front();
        lock.unlock();
        if (!work(request)) return false;
        lock.lock();
        queue.pop_front();
        popped();
        return queue.empty();
    }

    class RenderedIcons {
    public:
        bool Wanted(const std::string& key) { return !full.Find(key) && (larger.contains(key) || !list.Find(key)); }

        // A finished render; empty: no readable model, the glyph answers.
        void Done(const std::string& key, fusionframework::icons::Icon icon) {
            namespace icons = fusionframework::icons;
            list.Insert(key, icons::Downsample(icon, icons::kWidth, icons::kListIconSize));
            full.Insert(key, std::move(icon));
            larger.erase(key);
        }

        const fusionframework::icons::Icon* OnGrid(const std::string& key, int grid) {
            namespace icons = fusionframework::icons;
            auto& scaled = grid == icons::kListIconSize ? list : large;
            if (const auto* kept = scaled.Find(key)) return kept;
            const auto* source = full.Find(key);
            if (!source) {
                if (grid != icons::kListIconSize) larger.insert(key);
                return nullptr;
            }
            scaled.Insert(key, icons::Downsample(*source, icons::kWidth, grid));
            return scaled.Find(key);
        }

    private:
        fusionframework::icons::IconCache full, list{1024}, large{64};
        std::unordered_set<std::string> larger;  // asked on the 128 grid with no full render kept
    };
}
