#pragma once
namespace fusionhud::workshop {
    void Install();
    bool Active();
    // Any thread.
    bool MenuShown();
    bool Blocked();
    bool PanelOpen();
    void SwitchMode();
}

namespace fusionhud::workshop::modify {
    bool Placing();
}
