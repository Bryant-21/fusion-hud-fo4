#pragma once
#include "workshop/core/OutsidePanelRules.h"

// Sim Settlements 2's workshop panels (SS2HUD.swf, a HUDFramework widget) move out of our build menu's way while it is up.
// Only the movie's clips move: SS2 sends its positions to the movie and never reads them back, so nothing of this is saved.
// UI thread.
namespace fusionhud::workshop::panels {
    // Again whenever the menu or the panels may have changed. `width` and `height` are the screen's, in pixels. True while our
    // menu's top row must hide for SS2's headquarters bar.
    bool MoveAside(Menu menu, float width, float height);
    // Back to where SS2 has them.
    void PutBack();
}
