#pragma once
#include "special/core/SpecialRules.h"

#include <array>
#include <optional>
#include <string>

namespace fusionhud::special {
    struct Row {
        std::string label;  // the stat ("Strength"); the name row's: the character's name
        int value{};
        float x{}, y{}, width{}, height{};  // the stock row on the movie's 1280 x 720 stage
    };

    struct View {
        std::string caption;    // Caption_tf ("REGISTRATION FORM")
        std::string nameLabel;  // the name row's Name_tf ("Name:")
        std::array<Row, kRows> rows;
        int selected = -1;  // List_mc.selectedIndex
        int points{};
        std::string description;
        bool editing{};
        float time{};
    };

    // Draws only: the stock movie keeps its own input and Vault Boy, which sits in the right column.
    void Draw(const View& view);
    // While the name is typed the stock list ignores the mouse, so a press on the form outside the name is taken here: the
    // row pressed, or 0 for none.
    std::optional<int> PressOffName(const View& view);
}
