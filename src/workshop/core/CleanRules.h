#pragma once
// Clean Workshop: which of a settlement's references a clean scraps, how they are counted and how the scrapping is spread
// over frames.
#include "hud/UiText.h"

#include <cstdint>
#include <format>
#include <string>
#include <string_view>

namespace fusionhud::workshop::clean {
    // What the scan reads off one reference in the loaded cells.
    struct Facts {
        bool gone{};          // deleted, disabled or without 3D: nothing the player could point at
        bool actor{};         // alive or dead: settlers, companions, creatures, the player
        bool workbench{};     // this workshop, another one, its linked container or a crafting station
        bool powerArmor{};
        bool quest{};         // filled into a quest alias
        bool otherWorkshop{};  // built for another settlement
        bool strandsItems{};  // holds items a scrap would lose: only a container's go to the workbench
        bool ownPower{};      // a power connector the settlement came with: FO4 rewires those before its scrap, a clean can't
        bool held{};          // the object being placed or moved
        bool scrappable{};    // FO4's own scrap test
        bool inBuildArea{};
        bool built{};         // linked to this workshop: the player's, not the settlement's own clutter
    };

    // What a clean never touches, whatever FO4's scrap test says.
    constexpr bool Protected(const Facts& f) {
        return f.actor || f.workbench || f.powerArmor || f.quest || f.otherWorkshop || f.strandsItems || f.ownPower || f.held;
    }

    enum class Verdict { Keep, Built, Found };

    // The same test as scrapping the object by hand in workshop mode, less what is protected.
    constexpr Verdict Judge(const Facts& f) {
        if (f.gone || Protected(f) || !f.scrappable || !f.inBuildArea) return Verdict::Keep;
        return f.built ? Verdict::Built : Verdict::Found;
    }

    struct Counts {
        std::uint32_t built{}, found{};
        constexpr std::uint32_t Total() const { return built + found; }
        constexpr void Add(Verdict verdict) {
            if (verdict == Verdict::Built) ++built;
            else if (verdict == Verdict::Found) ++found;
        }
    };

    // FO4 recounts the settlement's resources and refills its shared container on every scrap, so thousands in one
    // frame would freeze the game: each frame scraps at least one, then more while its share lasts.
    struct Budget {
        double milliseconds{3.0};
        std::uint32_t most{64};
    };
    constexpr bool MoreThisFrame(std::uint32_t done, double spentMilliseconds, const Budget& budget = {}) {
        return done == 0 || (done < budget.most && spentMilliseconds < budget.milliseconds);
    }

    // The confirmation's text. It never offers an undo: a clean leaves no history.
    inline std::string Question(std::string_view settlement, const Counts& counts) {
        const auto total = counts.Total();
        auto text = std::vformat(fusionhud::i18n::Text("$FusionHUD_CleanQuestion", "Scrap {0} objects in {1}?"), std::make_format_args(total, settlement));
        if (counts.built && counts.found)
            text += " " + std::vformat(fusionhud::i18n::Text("$FusionHUD_CleanSplit", "{0} you built, {1} found here."),
                                       std::make_format_args(counts.built, counts.found));
        return text + " " +
               fusionhud::i18n::Text("$FusionHUD_CleanNoUndo", "Components and container contents go to the workbench. This can't be undone.");
    }
}
