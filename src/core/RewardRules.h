#pragma once
#include "fusionhud/HudExtras.h"

#include <optional>
#include <string>
#include <string_view>

namespace fusionhud::rewards {
    namespace hud = fusionui::screens::hud;

    enum class Presentation { Traditional, Banner };

    constexpr Presentation PresentationFor(std::string_view setting) {
        return setting == "traditional" ? Presentation::Traditional : Presentation::Banner;
    }

    struct Shown {
        std::optional<hud::Reward> banner;
        bool model{};
        std::string message;
    };

    // Only an item with stars is labelled legendary. A `featured` pickup (FO4's Inspect popup: a unique, a bobblehead, a
    // magazine, a mod's featured item) takes the same flyout and model without stars, with what it grants as its
    // description; a provider's plain item gets the non-legendary reward banner. Traditional posts the game's own pickup
    // message and drops a quest's grant list: the game reports its own AddItem grants.
    inline Shown Present(hud::Reward facts, Presentation how, bool featured = false) {
        using Kind = hud::RewardKind;
        const bool banner = how == Presentation::Banner;
        if (facts.kind == Kind::Item || facts.kind == Kind::Legendary) {
            auto line = facts.title;
            if (facts.count > 1) line += " (" + std::to_string(facts.count) + ")";
            if (!banner) return {std::nullopt, false, std::move(line)};
            if (facts.stars <= 0 && !featured) {
                return {hud::Reward{.kind = Kind::Rewards, .header = "$ITEMREWARD", .lines = {std::move(line)}, .age = facts.age, .id = facts.id}};
            }
            facts.kind = Kind::Legendary;
            const bool model = facts.form != nullptr;
            return {std::move(facts), model, {}};
        }
        if (facts.kind == Kind::Rewards && !banner) return {};
        return {std::move(facts)};
    }

    // A menu (Transfer, Pip-Boy, Inspect) hides the HUD without ending it: providers' rewards keep their last
    // readiness, so a featured pickup taken in a menu still waits for its banner instead of FO4's Inspect popup.
    constexpr bool RewardsShown(bool previous, bool extrasDrawing, bool menuOpen) {
        return extrasDrawing || !menuOpen ? extrasDrawing : previous;
    }
}
