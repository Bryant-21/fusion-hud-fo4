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

    // [Camera] fGunFOV, once a save or new game has set the camera's own.
    void AfterLoad();

    // Also persists to the ini the engine reads them from. Game thread.
    void Apply(const Choice& choice, bool save = true);

    // The ini that refused a save (a read-only file), empty once it takes one. Any thread.
    std::string UnsavedFile();
}
