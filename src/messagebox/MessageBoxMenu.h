#pragma once
// The stock menu stays open at alpha 0 and keeps its queue; presses go through its BGSCodeObj.onButtonPress, so
// callbacks and the next queued message work as in vanilla. When the native box can't take focus (another FusionUI
// window holds it, or the console is open) the stock box shows instead.
namespace fusionhud::messagebox {
    // kGameDataReady: chains MessageBoxMenu::AdvanceMovie and registers the box.
    void Install();
    // Main thread: the native box stands in for the stock MessageBoxMenu right now.
    bool Showing();

    void InstallExamineConfirm();
    // Main thread: the stock ExamineConfirmMenu is not on screen (the native box stands in, or is about to).
    bool ExamineConfirmShowing();

    // The stock hints stay at alpha 0 as the input layer: the arrow / number keys, the pad's face buttons and the
    // dialogue cursor's clicks reach the stock menu as in vanilla.
    void InstallMultiActivate();
}
