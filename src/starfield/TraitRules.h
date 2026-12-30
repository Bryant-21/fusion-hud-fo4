#pragma once
#include <algorithm>
#include <cstddef>
#include <span>
#include <vector>

namespace fusionhud::starfield {
// Traits that rule each other out (the faiths, the homes, ...) share a group; 0 goes with every other.
struct Trait {
    unsigned id{};
    int group{};
};

// Picking a trait puts out the one of its group; at the limit nothing else can be added.
inline void ToggleTrait(std::vector<int>& chosen, int index, std::span<const Trait> traits, std::size_t limit)
{
    if (std::erase(chosen, index)) return;
    if (const int group = traits[static_cast<std::size_t>(index)].group)
        std::erase_if(chosen, [&](int other) { return traits[static_cast<std::size_t>(other)].group == group; });
    if (chosen.size() < limit) chosen.push_back(index);
}
}
