#pragma once
#include <string>

namespace fusionui::screens::hud { struct Frame; }
namespace fusionhud::mwb {
    void Install();
    // The layout editor's sample; empty without MWB, which is the only one to fill the label.
    std::string SampleLabel();
    void SampleMode(bool automatic, bool hold, float seconds);
    void Drawing(bool active);
    void Apply(fusionui::screens::hud::Frame& frame);
    void DrawCheck(unsigned color);
}
