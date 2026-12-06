#pragma once
// The stock SleepWaitMenu stays open with its movie hidden (all but its sleep fade): the engine's own rules decide
// whether it opens, and its own Accept passes the time (PlayerCharacter::Wait / Sleep, Well Rested, HoursPassed).
namespace fusionhud::sleepwait {
    // kGameDataReady: chains SleepWaitMenu::AdvanceMovie and registers the menu.
    void Install();
}
