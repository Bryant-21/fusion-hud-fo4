#pragma once

namespace fusionhud::markers {
    void Install();
    // HUD advance thread. The game stops placing markers just past its compass's view (quests at 50 degrees, the rest at
    // 57.5); while on, it places every marker at its true bearing, all the way round. Only for while our compass covers it.
    void ReachPastView(bool on);
}
