#pragma once
// The HUD messages Fusion HUD draws, taken from the game's queue (core/MessageQueue.h has the rules).
#include "core/MessageQueue.h"

namespace fusionhud::messagefeed {
void Install();

// UI thread, each HUD frame that draws the messages: `seconds` pass for the rows, newest first. None while the game holds
// its messages back.
std::vector<messages::Row> Step(float seconds);

// Messages are the game's to draw again: what still waits goes back to its queue.
void HandBack();
void Clear();
}
