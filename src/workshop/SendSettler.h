#pragma once
// Workshop_CaravanMenu ("Send ... to"): settlers, supply lines, dismissed companions, Nuka-World raids and mods, through
// ObjectReference.OpenWorkshopSettlementMenu. The stock menu stays open with its movie hidden: it fills the list, words
// the title and the question, and answers the waiting script.
namespace fusionhud::sendsettler {
    // Any thread: the native list is up.
    bool Showing();
    // kGameDataReady: chains Workshop_CaravanMenu::AdvanceMovie and registers the menu.
    void Install();
}
