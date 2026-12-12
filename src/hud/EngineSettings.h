#pragma once
#include "hud/EngineSettingsRules.h"

namespace fusionhud::enginesettings {
    struct Row {
        Definition definition;
        std::size_t selected{};
    };

    // Game thread.
    std::vector<Row> Rows(Category category);

    std::optional<Row> RowFor(std::string_view label);

    std::optional<std::array<float, 3>> Color(const ColorTarget& target);

    // [QuickBoy] bDisableScreenEffects into the game's setting, this session only.
    void ApplyPipboyEffects();

    // Also persists to the ini the engine reads them from. Game thread.
    void Apply(const Choice& choice, bool save = true);
}
