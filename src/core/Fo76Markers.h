#pragma once
#include "fusionhud/HudExtras.h"
#include "fusionui/fo76/Markers.h"

namespace fusionhud::core::fo76markers {
    using fusionui::fo76::markers::Shape;
    using fusionui::screens::hud::MarkerKind;

    constexpr Shape World(MarkerKind kind) {
        switch (kind) {
        case MarkerKind::QuestMain: return Shape::QuestSquare;
        case MarkerKind::Quest: return Shape::QuestDiamond;
        case MarkerKind::SharedQuest: return Shape::Star;
        case MarkerKind::QuestDistance: return Shape::DistantDiamond;
        case MarkerKind::QuestNPC:
        case MarkerKind::Target:
        case MarkerKind::Recon: return Shape::TargetDiamond;
        default: return Shape::None;
        }
    }

    // Events keep their own icon in the tracker.
    constexpr Shape Tracker(bool mainQuest) { return mainQuest ? Shape::QuestSquare : Shape::QuestDiamond; }
}
