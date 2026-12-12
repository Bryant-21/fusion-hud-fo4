#pragma once
// FO4 crafts and scraps one at a time, so a run repeats the stock step: the player answers the first stock confirm, and
// each later step calls the bench's own StartBuildConfirm / ScrapItem again and answers its confirm, with the engine's
// checks every time (inspect/core/QuantityRules.h).
#include <string>

namespace RE { class IMenu; }

namespace fusionhud::inspect::quantity {
    void Install();
    // Each ExamineConfirmMenu frame (main thread): true when a run answered this confirm itself, so it stays hidden.
    bool OnConfirmFrame(RE::IMenu& confirm);
    // Main thread: the next confirm is a run's to answer (a later step, or a free build), so it never shows.
    bool Answering();
    // The confirm panel's subtitle while the player answers a run's first step ("x 5"); empty otherwise. Main thread.
    std::string Subtitle();
}
