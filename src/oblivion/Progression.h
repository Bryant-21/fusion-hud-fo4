#pragma once

// Read through B21_ImperialCity's B21IC_GetProgressionApi. Nothing registers without Imperial City; the tabs and the
// level-up menu stay away while the character does not play by Oblivion rules.
namespace fusionhud::oblivion {
    // kGameDataReady.
    void Install();
    // kPostLoadGame / kNewGame: the loaded character's level-up count is the new baseline, not a level-up.
    void AfterLoad();
}
