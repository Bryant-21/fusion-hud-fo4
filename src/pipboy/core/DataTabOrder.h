#pragma once
#include <cstdint>
#include <vector>

// The engine never selects a DATA tab index past its own three, so PipboyMenu::Call forwards each display tab D as
// the vanilla engine tab E whose data it shows: every quest category shows E=0.
namespace fusionhud::pipboy::core {
inline constexpr std::uint32_t kDataPage = 2;
inline constexpr std::uint32_t kVanillaDataTabCount = 3;
inline constexpr std::uint32_t kMaxDataRows = 16;

// One engine tab per display row; every vanilla engine tab must stay reachable.
inline bool ValidateDataLayout(const std::vector<std::uint32_t>& engineTabs)
{
    if (engineTabs.size() < kVanillaDataTabCount || engineTabs.size() > kMaxDataRows) return false;
    bool seen[kVanillaDataTabCount] = {};
    for (const auto e : engineTabs) {
        if (e >= kVanillaDataTabCount) return false;
        seen[e] = true;
    }
    for (const bool s : seen)
        if (!s) return false;
    return true;
}

// A row past the layout is a tab another mod appended to the page's names (PipboyTabs): it keeps
// the engine tab it would have without our rows, counted on from the vanilla three.
inline std::uint32_t DataEngineTabFor(const std::vector<std::uint32_t>& engineTabs, std::uint32_t d)
{
    const auto rows = static_cast<std::uint32_t>(engineTabs.size());
    return d < rows ? engineTabs[d] : kVanillaDataTabCount + (d - rows);
}

inline std::uint32_t DataDisplayFor(const std::vector<std::uint32_t>& engineTabs, std::uint32_t current,
                                    std::uint32_t engineTab)
{
    if (engineTab >= kVanillaDataTabCount)
        return static_cast<std::uint32_t>(engineTabs.size()) + (engineTab - kVanillaDataTabCount);
    if (current < engineTabs.size() && engineTabs[current] == engineTab) return current;
    for (std::uint32_t d = 0; d < engineTabs.size(); ++d)
        if (engineTabs[d] == engineTab) return d;
    return 0;
}
}
