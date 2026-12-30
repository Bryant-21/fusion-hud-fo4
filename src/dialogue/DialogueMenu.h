#pragma once
#include "dialogue/core/DialogueRules.h"

#include <string>
#include <vector>

namespace fusionhud::dialogue {
    // kGameDataReady: hooks DialogueMenu, EvaluateSpeechChallengeText and MenuControls.
    void Install();

    // Whether the player chose the list: only then are the four-way menus one too. On "auto" they stay FO4's cross.
    bool ListsFourOptions();

    // For remote control (RemoteControl.cpp); any thread.
    struct Offer {
        bool ready{};             // the box is up and takes a choice
        std::string blocked;      // why choices the game waits for cannot be taken here
        Layout layout{};
        std::vector<Option> options;
    };
    Offer Offered();
    // Takes option `index` of Offered() as a click on it would, on the menu's next frame.
    bool Choose(int index);
    enum class Chosen { Waiting, Taken, Dropped };
    struct ChoiceResult {
        Chosen state{};
        std::string text;  // the option the menu took
    };
    ChoiceResult LastChoice();
    // Registers hud.dialogue.* with Fusion MCP, when that is loaded.
    void InstallRemoteControl();
}
