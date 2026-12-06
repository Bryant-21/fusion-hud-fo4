#pragma once
// Legends re-checks every submit; these only keep the menu from offering what it would refuse.
#include "hud/UiText.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <numeric>
#include <string>
#include <vector>

namespace fusionhud::legends {
inline constexpr std::size_t kSkillSlots = 14;  // B21LOTW_SKILL_COUNT

using Points = std::array<std::int32_t, kSkillSlots>;

inline int Spent(const Points& points) { return std::accumulate(points.begin(), points.end(), 0); }

// shortcut: counts one skill per point; a tag skill gains iSkillPointsTagSkillMult per point, which the API does not
// report, so a tag skill near the cap can be offered a point Legends then clamps.
inline bool CanAdd(const Points& points, std::size_t slot, float base, int unspent, int maxSkill)
{
    return slot < kSkillSlots && Spent(points) < unspent && static_cast<int>(std::floor(base)) + points[slot] < maxSkill;
}

inline bool CanRemove(const Points& points, std::size_t slot) { return slot < kSkillSlots && points[slot] > 0; }

// Picks or drops `value`; a pick past `limit` is refused. Returns whether the set changed.
template <class T>
bool Toggle(std::vector<T>& chosen, T value, std::size_t limit)
{
    if (const auto it = std::ranges::find(chosen, value); it != chosen.end()) {
        chosen.erase(it);
        return true;
    }
    if (chosen.size() >= limit) return false;
    chosen.push_back(value);
    return true;
}

inline bool TagsValid(const std::vector<std::int32_t>& tags, int count, const std::array<bool, kSkillSlots>& used)
{
    if (count < 0 || tags.size() != static_cast<std::size_t>(count)) return false;
    for (std::size_t i = 0; i < tags.size(); ++i) {
        const auto slot = tags[i];
        if (slot < 0 || static_cast<std::size_t>(slot) >= kSkillSlots || !used[static_cast<std::size_t>(slot)]) return false;
        if (std::find(tags.begin(), tags.begin() + static_cast<std::ptrdiff_t>(i), slot) != tags.begin() + static_cast<std::ptrdiff_t>(i))
            return false;
    }
    return true;
}

struct PerkChoice {
    int rank{}, maxRank{};
    bool trait{}, eligible{};
    int level{};  // required character level
};

inline std::vector<std::size_t> PerkOrder(const std::vector<PerkChoice>& perks)
{
    std::vector<std::size_t> order;
    for (const bool eligible : {true, false})
        for (std::size_t i = 0; i < perks.size(); ++i)
            if (!perks[i].trait && perks[i].rank < perks[i].maxRank && perks[i].eligible == eligible) order.push_back(i);
    return order;
}

inline std::vector<std::size_t> BrowseOrder(const std::vector<PerkChoice>& perks, bool traits)
{
    std::vector<std::size_t> order;
    for (const int group : {0, 1, 2})
        for (std::size_t i = 0; i < perks.size(); ++i)
            if (perks[i].trait == traits && (perks[i].rank > 0 ? 0 : perks[i].eligible ? 1 : 2) == group) order.push_back(i);
    return order;
}

// The browse pages' line above a perk's or trait's description; `level` is the character's.
inline std::string PerkStatus(const PerkChoice& perk, int level)
{
    if (perk.trait)
        return perk.rank > 0 ? fusionhud::i18n::Text("$FusionHUD_ChosenTrait", "Chosen trait.")
                             : fusionhud::i18n::Text("$FusionHUD_TraitNotChosen", "Not chosen. Traits are picked when the character is made.");
    if (perk.rank >= perk.maxRank)
        return perk.maxRank > 1 ? std::vformat(fusionhud::i18n::Text("$FusionHUD_PerkTakenAllRanks", "Taken, all {} ranks."), std::make_format_args(perk.maxRank))
                                : fusionhud::i18n::Text("$FusionHUD_PerkTaken", "Taken.");
    if (perk.rank > 0)
        return perk.eligible
                   ? std::vformat(fusionhud::i18n::Text("$FusionHUD_PerkRankNextAvailable", "Rank {} of {}. The next rank is available now."),
                                  std::make_format_args(perk.rank, perk.maxRank))
                   : std::vformat(fusionhud::i18n::Text("$FusionHUD_PerkRankNextLocked", "Rank {} of {}. The next rank is not available yet."),
                                  std::make_format_args(perk.rank, perk.maxRank));
    if (perk.eligible) return fusionhud::i18n::Text("$FusionHUD_PerkAvailableNow", "Available now.");
    return perk.level > level ? std::vformat(fusionhud::i18n::Text("$FusionHUD_RequiresLevelN", "Requires level {}."), std::make_format_args(perk.level))
                              : fusionhud::i18n::Text("$FusionHUD_PerkRequirementsNotMet", "Its requirements are not met.");
}
}

namespace fusionhud::legends {
inline bool AllocationDone(int remaining, bool anyAddable) { return remaining <= 0 || !anyAddable; }

enum class PerkPick { None, Mark, Commit };
inline PerkPick PickPerk(std::uint32_t marked, std::uint32_t row, bool eligible)
{
    if (!eligible || row == 0) return PerkPick::None;
    return row == marked ? PerkPick::Commit : PerkPick::Mark;
}
}
