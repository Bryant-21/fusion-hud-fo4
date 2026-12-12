#pragma once
// A provider can claim the key briefly through FUSIONHUD_Provider::healBlocked (Tales while fishing).

#include <optional>
#include <string>

namespace RE {
    class AlchemyItem;
    class PlayerCharacter;
}

namespace fusionhud::heal {
    // `displayed`: with the player's perks and difficulty applied (nsStatsMenuUtils::GetEffectDisplayInfo), else the
    // record's own numbers.
    float Healing(RE::AlchemyItem& item, RE::PlayerCharacter& player, float maximum, bool displayed = false);
    // Health points still to come from the heals running on the player. Game thread.
    float Pending(RE::PlayerCharacter& player);
    // `at` is steady-clock seconds. Any thread.
    struct Use {
        std::string name;
        int left{};
        double at{};
    };
    std::optional<Use> LastUse();
    void Install();
    void BeforeLoad();
    void AfterLoad();
}
