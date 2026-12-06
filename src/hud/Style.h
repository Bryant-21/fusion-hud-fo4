#pragma once
#include "fusionui/GameStyle.h"
#include "fusionui/fo76/Theme.h"
#include "fusionui/modern/Theme.h"

#include <string>
#include <string_view>

namespace fusionhud::style {
    // FusionUI.toml [Style] sStyle (the framework's game style, shown here as [General] sStyle); "auto" follows the fitted Pip-Boy model's style (bStyleFollowsPipboy), then the providers' style, else fo76. Re-read at most once a second, any thread.
    fusionui::modern::theme::Family Family();
    using fusionui::gamestyle::ResolveStyleName;
    bool Minimal();
    bool London();
    inline bool Fo4() { return Family() == fusionui::modern::theme::Family::Fallout4; }
    // [General] sColorScheme hud|dark|fo76|starfield, as the Fallout 76 styles' scheme; anything else is hud. Starfield
    // draws them as Dark: its white over the Fallout 76 styles' dark backers.
    using fusionui::gamestyle::ParseColorScheme;
    // sColorScheme starfield: Starfield's own white replaces the HUD colour in every style, and the Starfield style
    // draws its literal greys, yellow and backers (fusionui::styles::starfield::Ink) instead of shades of the HUD colour.
    using fusionui::gamestyle::StarfieldScheme;
    bool Starfield();
    fusionui::fo76::theme::ColorScheme Scheme(fusionui::modern::theme::Family family);
    // [General] sHighlightColor: "auto", or RRGGBB hex for the player's own highlight. Opaque colour, 0 for automatic
    // (anything that is not six hex digits).
    using fusionui::gamestyle::ParseHighlight;
    ImU32 Highlight();
}
