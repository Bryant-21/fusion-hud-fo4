#include "hud/Providers.h"

#include <algorithm>
#include <set>

namespace fusionhud::providers {
    namespace {
        std::mutex mutex;
        std::shared_ptr<const std::vector<Entry>> entries;  // null reads as empty: constant-initialized before any Register

        const std::shared_ptr<const std::vector<Entry>>& Empty() {
            static const auto empty = std::make_shared<const std::vector<Entry>>();
            return empty;
        }

        // Under `mutex`. Rows, quests and markers each take a snapshot, so a copy per snapshot cost more than the callbacks.
        void Publish(std::vector<Entry> next) {
            auto published = std::make_shared<std::vector<Entry>>(std::move(next));
            for (auto& kept : *published) kept.provider.name = kept.name.c_str();
            entries = std::move(published);
        }
    }

    bool Register(const FUSIONHUD_Provider* provider) {
        if (!provider || provider->size < offsetof(FUSIONHUD_Provider, style) || !provider->name || !*provider->name) return false;
        Entry entry;
        // An older provider's struct is shorter; the callbacks it does not have stay null.
        std::memcpy(&entry.provider, provider, std::min<std::size_t>(provider->size, sizeof(FUSIONHUD_Provider)));
        entry.provider.size = sizeof(FUSIONHUD_Provider);
        entry.name = provider->name;
        entry.provider.name = nullptr;
        std::scoped_lock lock(mutex);
        auto next = entries ? *entries : std::vector<Entry>{};
        std::erase_if(next, [&](const Entry& old) { return old.name == entry.name; });
        next.push_back(std::move(entry));
        std::ranges::stable_sort(next, [](const Entry& a, const Entry& b) {
            return a.provider.priority != b.provider.priority ? a.provider.priority > b.provider.priority : a.name < b.name;
        });
        Publish(std::move(next));
        return true;
    }

    void Unregister(const char* name) {
        if (!name) return;
        std::scoped_lock lock(mutex);
        auto next = entries ? *entries : std::vector<Entry>{};
        std::erase_if(next, [&](const Entry& entry) { return entry.name == name; });
        Publish(std::move(next));
    }

    bool FirstThrow(const std::string& provider, const char* callback) {
        static std::set<std::pair<std::string, std::string>> thrown;
        std::scoped_lock lock(mutex);
        return thrown.emplace(provider, callback).second;
    }

    Entries Snapshot() {
        std::scoped_lock lock(mutex);
        return Entries{entries ? entries : Empty()};
    }

    void Clear() {
        std::scoped_lock lock(mutex);
        entries.reset();
    }
}
