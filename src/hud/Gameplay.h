#pragma once

namespace fusionhud::gameplay {
    // The player walks around with every control: no menu, console, text entry, V.A.T.S., chair or workshop has the input and
    // no script has taken a control. `besidePrompts`: also while quick loot or a multi-activate prompt is up.
    bool InControl(bool besidePrompts = false);
}
