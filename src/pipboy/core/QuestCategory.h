#pragma once
#include <cstdint>

// The Pip-Boy DATA tab of a quest nobody categorises: its own TESQuest::data.questType. 0 main, 1 side, 2 misc.
namespace fusionhud::pipboy::core {
    inline std::uint32_t ClassifyFo4QuestType(std::int8_t type) {
        if (type == 1) return 0;
        if ((type >= 2 && type <= 5) || type == 7 || (type >= 8 && type <= 14)) return 1;
        return 2;
    }
}
