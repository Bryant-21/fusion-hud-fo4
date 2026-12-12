#pragma once
#include <algorithm>
#include <cstdint>
#include <limits>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fusionhud::arealoot {
    struct Settings {
        bool enabled{true};
        bool quickLoot{true};
        bool stackItems{};
        float distance{2100.0F};

        bool operator==(const Settings&) const = default;
        bool QuickLootEnabled() const { return enabled && quickLoot; }

        template <class Document>
        static Settings From(const Document& ini) {
            Settings out;
            out.enabled = ini.GetBool("AreaLoot", "bEnabled", out.enabled);
            out.quickLoot = ini.GetBool("AreaLoot", "bQuickLoot", out.quickLoot);
            out.stackItems = ini.GetBool("AreaLoot", "bStackItems", out.stackItems);
            const auto distance = ini.GetFloat("AreaLoot", "fDistance", out.distance);
            if (distance > 0) out.distance = static_cast<float>(distance);
            return out;
        }
    };

    template <class Sources, class Count, class Take>
    std::uint32_t TakeAcrossSources(const Sources& sources, std::uint32_t requested, Count count, Take take) {
        auto remaining = requested;
        for (const auto& source : sources) {
            if (!remaining) break;
            const auto amount = std::min(remaining, count(source));
            if (amount) remaining -= std::min(amount, take(source, amount));
        }
        return requested - remaining;
    }
}

namespace fusionhud::corpses {
    enum class Filter { kAll, kKills };
    inline Filter ParseFilter(std::string_view value) { return value == "kills" ? Filter::kKills : Filter::kAll; }

    struct Sighting {
        std::uint32_t actor{}, visual{};
        float distance{};
        bool operator==(const Sighting&) const = default;
    };

    // A scan walks every reference of the cells it overlaps, so it reaches this far past the radius and runs again only
    // after this distance or a cell change.
    inline constexpr float kScanReach = 4096.0F;
    struct ScanFacts {
        bool first{}, afterDeath{}, stale{}, radiusChanged{}, cellChanged{};
        float moved{};
    };
    inline bool ScanDue(const ScanFacts& facts) {
        return facts.first || facts.afterDeath || facts.stale || facts.radiusChanged || facts.cellChanged || facts.moved >= kScanReach;
    }

    // A corpse's inventory is read when it first comes into range and again only after a container change names it; a
    // load clears everything (kills are credited for the session).
    class MarkerCache {
    public:
        void RecordDeath(std::uint32_t actor, bool teamKill) {
            if (teamKill) kills_.insert(actor);
            else kills_.erase(actor);
            Invalidate(actor);
        }

        void Invalidate(std::uint32_t actor) {
            if (const auto found = known_.find(actor); found != known_.end()) found->second.dirty = true;
        }

        // hasLoot(actor) runs only for new or invalidated ones.
        template <class HasLoot>
        void Refresh(const std::vector<Sighting>& inRange, HasLoot&& hasLoot) {
            std::unordered_map<std::uint32_t, Entry> next;
            for (const auto& seen : inRange) {
                const auto found = known_.find(seen.actor);
                Entry entry = found == known_.end() ? Entry{} : found->second;
                if (found == known_.end() || entry.dirty) entry = Entry{hasLoot(seen.actor)};
                entry.visual = seen.visual;
                entry.distance = seen.distance;
                next.insert_or_assign(seen.actor, entry);
            }
            known_ = std::move(next);
        }

        std::vector<Sighting> Lootable(Filter filter, float within = std::numeric_limits<float>::max()) const {
            std::vector<Sighting> out;
            for (const auto& [actor, entry] : known_)
                if (entry.loot && entry.distance <= within && (filter == Filter::kAll || kills_.contains(actor)))
                    out.push_back({actor, entry.visual, entry.distance});
            return out;
        }

        std::vector<std::uint32_t> Marked(Filter filter, float within = std::numeric_limits<float>::max()) const {
            std::vector<std::uint32_t> out;
            for (const auto& seen : Lootable(filter, within)) out.push_back(seen.visual);
            return out;
        }

        void Clear() {
            known_.clear();
            kills_.clear();
        }

    private:
        struct Entry {
            bool loot{};
            bool dirty{};
            std::uint32_t visual{};
            float distance{};
        };
        std::unordered_map<std::uint32_t, Entry> known_;
        std::unordered_set<std::uint32_t> kills_;
    };
}
