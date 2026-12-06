#pragma once
// A provider's death flow (a respawn) supplies its frame and acts on the respawn key (fusionhud/Abi.h, deathFrame /
// deathAction).
namespace fusionhud::death {
    // kGameDataReady: registers the overlay and the respawn keys, and starts the 100 ms poll.
    void Install();
    bool Enabled();
}
