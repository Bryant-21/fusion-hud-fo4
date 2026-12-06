#pragma once
// The stock menu stays open with its 3D book culled and its hint bar hidden; page turns, Take and Exit go back through
// BookMenu's own AnimatePageFlip / OnButtonEventRelease.
namespace fusionhud::book {
    // kGameDataReady: chains BookMenu::AdvanceMovie and registers the reader.
    void Install();
}
