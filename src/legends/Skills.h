#pragma once

// Read through B21_LegendsOfTheWasteland's B21LOTW_GetSkillsApi. Nothing registers without Legends; the hint and the
// level-up menu stay away while the ruleset is NONE.
namespace fusionhud::legends::skills {
    // kGameDataReady.
    void Install();
    // kPostLoadGame / kNewGame: the loaded character's level-up count is the new baseline, not a level-up.
    void AfterLoad();
    // A script's ShowLevelUpMenuEx: opens the level-up menu (main thread) when points or perks are pending; false without Legends.
    bool ShowLevelUp();
}
