#pragma once
#include "looks/core/BodyRecords.h"

namespace RE {
    class TESNPC;
}

namespace fusionhud::looks::face {
    // kGameDataReady.
    void Install();

    bool HasMakeup();
    // What the save keeps of a character whose record has `before`.
    std::vector<body::Makeup> KeptMakeup(const RE::TESNPC& npc, const std::vector<body::Makeup>& before);
    // Puts back what the character lost while its pack was missing. The 3D changes with the next rebuild.
    bool RestoreMakeup(RE::TESNPC& npc, const std::vector<body::Makeup>& kept);
}
