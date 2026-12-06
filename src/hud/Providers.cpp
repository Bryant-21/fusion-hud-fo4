#include "hud/Providers.h"

#include <algorithm>

namespace fusionhud::providers {
    namespace {
        std::mutex mutex;
        std::vector<Entry> entries;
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
        std::erase_if(entries, [&](const Entry& old) { return old.name == entry.name; });
        entries.push_back(std::move(entry));
        std::ranges::stable_sort(entries, [](const Entry& a, const Entry& b) {
            return a.provider.priority != b.provider.priority ? a.provider.priority > b.provider.priority : a.name < b.name;
        });
        for (auto& kept : entries) kept.provider.name = kept.name.c_str();
        return true;
    }

    void Unregister(const char* name) {
        if (!name) return;
        std::scoped_lock lock(mutex);
        std::erase_if(entries, [&](const Entry& entry) { return entry.name == name; });
        for (auto& kept : entries) kept.provider.name = kept.name.c_str();
    }

    std::vector<Entry> Snapshot() {
        std::scoped_lock lock(mutex);
        auto copy = entries;
        for (auto& kept : copy) kept.provider.name = kept.name.c_str();
        return copy;
    }

    void Clear() {
        std::scoped_lock lock(mutex);
        entries.clear();
    }
}
