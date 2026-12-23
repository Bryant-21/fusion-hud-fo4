#pragma once
// Clean Workshop: scraps everything the player could scrap by hand inside the open workshop's build area, a few objects
// a frame. Main thread, in workshop mode. Asked in the workshop menu's own panel, never an engine message box, so Quick
// Confirm (which answers only those) can never accept it.
#include "workshop/core/CleanRules.h"

#include <string>

namespace RE { class TESObjectREFR; }

namespace fusionhud::workshop::clean {
    // Scans the loaded cells; the list waits for Start or Drop.
    Counts Ask(RE::TESObjectREFR& workshop);
    // The confirmation's text while a list waits, else empty.
    std::string Asking();
    void Drop();
    void Start();
    bool Running();
    // "Scrapping 120 of 900" while running, else empty.
    std::string Progress();
    // Every workshop menu frame, with the workshop the menu is open at.
    void Tick(RE::TESObjectREFR* workshop);
    // The workshop menu closed or a game loads: an unfinished clean stops where it is.
    void Stop();
}
