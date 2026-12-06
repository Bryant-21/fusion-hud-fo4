#pragma once

// Read through B21_NorthernFables' B21NF_GetProgressionApi. Nothing registers without Northern Fables; everything
// stays away while its active() is 0.
namespace fusionhud::skyrim {
    // kGameDataReady.
    void Install();
    // kPostLoadGame / kNewGame: the loaded character's sequences are the new baseline, not new level-ups.
    void AfterLoad();
}
