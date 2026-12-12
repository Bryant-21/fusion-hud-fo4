#pragma once
#include <string_view>

namespace fusionhud::looks::choice {
    struct Scene {
        bool looksMenuInstalled = false;
        bool cbbe = false;
        bool conversionStart = false;  // a converted game's own character creation
        bool convertedRace = false;    // the edited character wears the look of one: LooksMenu has none of its parts
    };

    // [LooksMenu] sShowLooksMenu. Without LooksMenu there is nothing to stand aside for.
    constexpr bool UseLooksMenu(std::string_view setting, const Scene& scene) {
        if (!scene.looksMenuInstalled || setting == "fusion") return false;
        if (setting == "looksmenu") return true;
        return scene.cbbe && !scene.conversionStart && !scene.convertedRace;
    }
}
