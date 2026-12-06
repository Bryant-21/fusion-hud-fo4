#pragma once
// Draw only: the stock movie keeps the keyboard, the pad and the scroll.
#include "menus/core/MenuRules.h"

#include <memory>
#include <string>
#include <vector>

namespace fusionhud::menupages {
    struct TopicRow {
        std::string label;
        bool dim = false;
    };

    struct Topics {
        std::vector<TopicRow> rows;
        int selected = -1;
        std::string title, body;
        std::string note;      // a line under the title (an add-on's INSTALLED / AVAILABLE)
        bool noteDim = false;
        std::string empty;
        float scroll = 0.0F;   // 0..1 through the body, the stock text field's position
        bool wideList = false; // installed content: FO4's InstalledContentList is wider than its HelpList
        enum class Kind { Help, InstalledContent, AddOns } kind = Kind::Help;  // names the fo76 style's name plate
    };

    struct TopicsResult {
        int hovered = -1;
    };
    TopicsResult DrawTopics(const Topics& topics);

    // The credits roll; `position` is the stock roll's line index (menus::CreditsIndex).
    struct Credits {
        std::shared_ptr<const menus::CreditsText> text;
        double position = 0.0;
    };
    void DrawCredits(const Credits& credits);
}
