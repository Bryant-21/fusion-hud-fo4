#pragma once
#include "fusionhud/Hud.h"
#include "fusionhud/HudExtras.h"
#include "fusionui/QuestMarkers.h"

namespace fusionhud::core::stylemarkers {
    using fusionui::quest_markers::Mark;

    inline Mark World(const fusionui::screens::hud::WorldMarker& marker) {
        using fusionui::screens::hud::MarkerKind, fusionui::screens::hud::MarkerType;
        const bool main = marker.kind == MarkerKind::QuestMain;
        if (marker.type == MarkerType::QuestDoor) return fusionui::quest_markers::Quest(main, true);
        if (marker.type == MarkerType::Companion) return marker.icon == "compass.pet" ? Mark::Pet : Mark::None;
        if (marker.type != MarkerType::Quest) return Mark::None;
        return marker.kind == MarkerKind::QuestNPC ? Mark::Person : marker.kind == MarkerKind::SharedQuest ? Mark::Shared
                                                                                                         : fusionui::quest_markers::Quest(main, false);
    }

    inline Mark Compass(const fusionui::screens::hud::CompassMarker& marker) {
        if (marker.icon == "compass.enemy") return marker.pet ? Mark::Pet : Mark::None;
        if (!marker.icon.starts_with("compass.quest")) return Mark::None;
        return fusionui::quest_markers::Quest(marker.mainQuest || marker.icon == "compass.quest.main", marker.icon == "compass.quest.door");
    }
}
