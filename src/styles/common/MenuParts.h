#pragma once
#include "styles/Controls.h"
#include "styles/Frames.h"
#include "fusionui/fo4/Hud.h"
#include "fusionui/fo76/Theme.h"

#include <string>

namespace fusionhud::menuparts {
    using namespace fusionui::styles::hudDraw;
    using namespace fusionui::styles::controls;
    namespace frames = fusionui::styles::frames;
    using fusionui::modern::theme::Family;
    using Rect = fusionui::styles::controls::Rect;

    inline Family FamilyNow() { return fusionui::modern::theme::CurrentAppearance().family; }
    inline bool Classic() { return FamilyNow() == Family::Fallout3 || FamilyNow() == Family::NewVegas; }
    inline float Width() { return kit::CurrentStage().w / Scale(); }

    using frames::Caption;
    using frames::Highlight;
    using frames::OnHighlight;
    using fusionui::styles::controls::kScreenHintY;

    // The HUD's button-hint bar, a movable HUD part: the stock bar's place (bottom centre), or the fo76 style's bar where its
    // full-screen menus draw theirs (ScreenHints).
    inline int HudHintBar(std::span<const fusionui::fo4::Hint> hints) {
        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::HintBar);
        return FamilyNow() == Family::Fallout76 ? fusionui::fo76::HintBar(hints, kFo76ScreenHintY) : Hints(hints, 676, fusionui::common::HudColor());
    }
}
