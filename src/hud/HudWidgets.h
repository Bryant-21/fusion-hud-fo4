#pragma once

#include <string>
#include <vector>

#include "core/HudWidgetRules.h"

namespace Scaleform::GFx { class Value; }

// The widgets other mods load through HUDFramework.
namespace fusionhud::hudwidgets {
std::string Describe(const Scaleform::GFx::Value& hudRoot);
// Puts the player's choices on the widgets, after FO4's advance. True when the movie has to be captured again.
bool Arrange(const Scaleform::GFx::Value& hudRoot);
// Gives the widgets the mod's own values back, before FO4's advance runs the commands that may read or change them.
void Restore(const Scaleform::GFx::Value& hudRoot);
// The widgets loaded now; any thread.
std::vector<Widget> Loaded();
}
