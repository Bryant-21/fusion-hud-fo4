#pragma once
#include <cstdint>
#include <optional>

// The Pip-Boy DATA tab of a quest nobody categorises: its own TESQuest::data.questType. 0 main, 1 side, 2 misc.
namespace fusionhud::pipboy::core {
    inline std::uint32_t ClassifyFo4QuestType(std::int8_t type) {
        if (type == 1) return 0;
        if ((type >= 2 && type <= 5) || type == 7 || (type >= 8 && type <= 14)) return 1;
        return 2;
    }

    // FO4 files quests of this type under one Miscellaneous row and shows only their objectives; their own names are
    // often untranslated working titles.
    inline constexpr std::int8_t kMiscellaneousQuest = 6;

    inline bool ShowsName(bool claimed, std::int8_t type) { return claimed || type != kMiscellaneousQuest; }

    inline std::uint32_t QuestTab(std::optional<int> claimed, std::int8_t type) {
        return claimed && *claimed >= 0 && *claimed <= 4 ? static_cast<std::uint32_t>(*claimed) : ClassifyFo4QuestType(type);
    }
}
