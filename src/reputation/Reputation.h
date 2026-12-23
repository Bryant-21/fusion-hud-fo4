#pragma once

namespace fusionhud::reputation {
    void Install();
    // A converted New Vegas reputation (its fame ActorValue, as SetMapMarkerRep stores it): the faction's name and its
    // title from Fusion Framework's reputation module (no title while it is dormant). Empty name for an unknown form. Game thread.
    struct Standing {
        std::string faction, title;
    };
    Standing StandingOf(std::uint32_t fameValue);
}
