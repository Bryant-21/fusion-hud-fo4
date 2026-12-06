#pragma once
#include "fusionhud/Abi.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace fusionhud::pull::workshop {
    struct Category {
        std::optional<std::string> label, icon;
        bool hide{};
    };
    Category CategoryOf(const void* node, const void* keyword);

    struct Recipe {
        std::optional<std::string> label;
        std::string thumbnail, thumbnailFile;
        std::optional<bool> learned;
        const void* variantGroup{};
        std::string variantGroupName;
        bool hide{};
    };
    Recipe RecipeOf(const void* node, const void* recipe, const void* object);

    struct ProviderCategory {
        std::string provider, id, label, icon;
        bool modify{}, first{}, enabled{};
    };
    std::vector<ProviderCategory> Categories(const FUSIONHUD_WorkshopState& state);

    struct Tile {
        std::string id, label, thumbnail, thumbnailFile, action;
        std::int32_t state{};
        const void* recipe{};
        const void* preview{};
        bool selected{};
    };
    std::vector<Tile> Tiles(const FUSIONHUD_WorkshopState& state, const std::string& provider, const std::string& category);

    struct Row {
        int section{};
        std::string icon, label, value;
        bool missing{};
    };
    struct Card {
        std::optional<std::string> name, banner, description, built;
        std::optional<int> stored;
        bool requirements{};  // section-0 rows replace the host's
        std::vector<Row> rows;
    };
    Card CardOf(const FUSIONHUD_WorkshopState& state);

    struct Hint {
        std::string provider, id, event, key, gamepad, label;
        std::uint32_t keyboard{};
        bool enabled{};
    };
    struct Frame {
        std::optional<std::pair<float, float>> budget;  // built, stored
        std::optional<float> blueprintBudget;
        std::optional<std::string> message, blocker;
        bool hide{}, passInput{}, cameraDot{}, unbuildableGhost{};
        std::string helpTop, helpBottom;
        std::optional<bool> hostHints;
        std::string listProvider, listTitle;
        std::vector<std::string> list;
        std::vector<Hint> hints;
    };
    Frame FrameOf(const FUSIONHUD_WorkshopState& state);

    const void* LockRecipe(std::int32_t level);

    bool Action(const FUSIONHUD_WorkshopState& state, std::int32_t action, const std::string& provider = {}, const std::string& id = {},
                std::uint32_t value = 0);
}
