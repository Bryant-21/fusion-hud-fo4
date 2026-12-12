#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fusionhud::workshop::modify {
struct FormKey {
    std::string plugin;
    std::uint32_t object{};
    bool operator==(const FormKey&) const = default;
};
struct FormKeyHash {
    std::size_t operator()(const FormKey& key) const noexcept
    {
        return std::hash<std::string>{}(key.plugin) ^ (std::size_t{key.object} * 0x9E3779B97F4A7C15ULL);
    }
};

// The workshop tree is read depth first, so everything under one folder is a single run.
template <class Entries, class Path>
std::pair<std::size_t, std::size_t> PrefixSpan(const Entries& entries, std::span<const std::uint32_t> prefix, Path path)
{
    const auto head = [&](const auto& entry) {
        const std::span<const std::uint32_t> full(std::invoke(path, entry));
        return full.first(std::min(full.size(), prefix.size()));
    };
    const auto before = [&](const auto& entry) { return std::ranges::lexicographical_compare(head(entry), prefix); };
    const auto within = [&](const auto& entry) { return !std::ranges::lexicographical_compare(prefix, head(entry)); };
    const auto begin = std::ranges::begin(entries), end = std::ranges::end(entries);
    const auto first = std::partition_point(begin, end, before);
    const auto last = std::partition_point(first, end, within);
    return {static_cast<std::size_t>(first - begin), static_cast<std::size_t>(last - begin)};
}

struct CatalogEntry {
    // art: the recipe's menu art object, which FO4's workshop bar shows instead of the object when present.
    FormKey recipe, object, art, keyword, variantGroup;
    // The variant group as the build tiles key it: a provider's pointer (any pointer, never read), else the form list.
    std::uintptr_t group{};
    std::uint32_t variant{};
    std::vector<std::uint32_t> path;
    std::string label;
    bool learned{}, buildable{}, affordabilityKnown{};
    bool placementSupported{true};
    std::uint8_t formType{};
    std::array<std::int16_t, 6> bounds{};
    bool operator==(const CatalogEntry&) const = default;
    bool SameRecipe(const CatalogEntry& other) const
    {
        return recipe == other.recipe && object == other.object && keyword == other.keyword && variant == other.variant;
    }
};

// Catalog positions by object, ascending.
using ObjectIndex = std::unordered_map<FormKey, std::vector<std::uint32_t>, FormKeyHash>;
inline ObjectIndex IndexByObject(std::span<const CatalogEntry> entries)
{
    ObjectIndex index;
    for (std::uint32_t i = 0; i < entries.size(); ++i) index[entries[i].object].push_back(i);
    return index;
}
inline std::span<const std::uint32_t> Positions(const ObjectIndex& index, const FormKey& object)
{
    const auto found = index.find(object);
    return found == index.end() ? std::span<const std::uint32_t>{} : std::span<const std::uint32_t>(found->second);
}

inline bool SameVariantGroup(const CatalogEntry& a, const CatalogEntry& b)
{
    return a.group && a.group == b.group &&
        a.path.size() == b.path.size() && !a.path.empty() &&
        std::equal(a.path.begin(), a.path.end() - 1, b.path.begin());
}

// FO4 has no replacement categories or snap groups, so a replacement is another variant of the same item, or a recipe
// beside it of the same form type whose bounds match within 2 units.
inline bool CanReplace(const CatalogEntry& old, const CatalogEntry& candidate)
{
    if (!candidate.placementSupported || !candidate.learned || candidate.object.plugin.empty() || candidate.object == old.object)
        return false;
    if (SameVariantGroup(old, candidate)) return true;
    if (!old.formType || old.formType != candidate.formType || old.path.size() != candidate.path.size() || old.path.empty() ||
        !std::equal(old.path.begin(), old.path.end() - 1, candidate.path.begin())) return false;
    for (std::size_t i = 0; i < old.bounds.size(); ++i)
        if (std::abs(old.bounds[i] - candidate.bounds[i]) > 2) return false;
    return true;
}

// `entries` in depth-first order (paths ascending), as ReadCatalog gives them; `index` is IndexByObject(entries).
inline std::vector<std::uint32_t> ReplaceCandidates(std::span<const CatalogEntry> entries, const ObjectIndex& index, const FormKey& object)
{
    std::vector<std::uint32_t> result;
    for (const auto at : Positions(index, object)) {
        const auto& old = entries[at];
        if (old.path.empty()) continue;
        // CanReplace takes only the old entry's siblings, which all sit under its parent folder.
        const auto [first, last] = PrefixSpan(entries, std::span(old.path).first(old.path.size() - 1), &CatalogEntry::path);
        for (auto i = static_cast<std::uint32_t>(first); i < last; ++i)
            if (CanReplace(old, entries[i]) && std::ranges::none_of(result, [&](auto id) { return entries[id].object == entries[i].object; }))
                result.push_back(i);
    }
    std::ranges::sort(result);
    return result;
}

enum class RecipeFilter { All, Learned, Buildable, Unknown, Recent };
class RecentRecipes {
public:
    void Record(CatalogEntry entry)
    {
        std::erase_if(entries, [&](const auto& old) { return old.SameRecipe(entry); });
        entry.path.clear();
        entries.insert(entries.begin(), std::move(entry));
        if (entries.size() > 20) entries.resize(20);
    }
    std::vector<CatalogEntry> Resolve(std::span<const CatalogEntry> live, const ObjectIndex& index) const
    {
        std::vector<CatalogEntry> result;
        for (const auto& old : entries) {
            const auto positions = Positions(index, old.object);
            const auto found = std::ranges::find_if(positions, [&](auto at) { return old.SameRecipe(live[at]); });
            if (found != positions.end()) result.push_back(live[*found]);
        }
        return result;
    }
    std::vector<CatalogEntry> entries;
};
}
