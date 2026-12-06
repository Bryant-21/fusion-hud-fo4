#pragma once
namespace fusionhud::workshop {
    void Install();
    bool Active();
    bool Blocked();
    bool PanelOpen();
    void SwitchMode();
}

namespace fusionhud::workshop::modify {
    bool Placing();
}
