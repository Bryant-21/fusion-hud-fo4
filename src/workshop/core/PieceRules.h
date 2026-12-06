#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fusionhud::workshop::modify {
struct FormKey {
    std::string plugin;
    std::uint32_t object{};
    bool operator==(const FormKey&) const = default;
};

struct CatalogEntry {
    // art: the recipe's menu art object, which FO4's workshop bar shows instead of the object when present.
    FormKey recipe, object, art, keyword, variantGroup;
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

inline bool SameVariantGroup(const CatalogEntry& a, const CatalogEntry& b)
{
    return !a.variantGroup.plugin.empty() && a.variantGroup == b.variantGroup &&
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

inline std::vector<std::uint32_t> ReplaceCandidates(std::span<const CatalogEntry> entries, const FormKey& object)
{
    std::vector<std::uint32_t> result;
    for (const auto& old : entries) {
        if (old.object != object) continue;
        for (std::uint32_t i = 0; i < entries.size(); ++i)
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
    std::vector<CatalogEntry> Resolve(std::span<const CatalogEntry> live) const
    {
        std::vector<CatalogEntry> result;
        for (const auto& old : entries) {
            const auto found = std::ranges::find_if(live, [&](const auto& entry) { return old.SameRecipe(entry); });
            if (found != live.end()) result.push_back(*found);
        }
        return result;
    }
    std::vector<CatalogEntry> entries;
};
}
