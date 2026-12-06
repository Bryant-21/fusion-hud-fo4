#pragma once

namespace fusionhud::reputation {
    void Install();
    // A converted New Vegas reputation (its fame ActorValue, as SetMapMarkerRep stores it): the faction's name and its
    // title from B21_KarmaReputation (no title without the mod). Empty name for an unknown form. Game thread.
    struct Standing {
        std::string faction, title;
    };
    Standing StandingOf(std::uint32_t fameValue);
}
