#pragma once
#include "fusionhud/HudExtras.h"

#include <memory>

namespace fusionhud::clockwidget {
// Takes up [Clock]: the layout editor lists the widget while it is on. Any thread.
void Sync();
// The game's date and time as the widget shows them, written anew only when the minute or the settings change; null while
// it is off. UI thread.
std::shared_ptr<const fusionui::screens::hud::Clock> Now();
}
