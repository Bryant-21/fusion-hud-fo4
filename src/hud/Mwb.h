#pragma once
namespace fusionui::screens::hud { struct Frame; }
namespace fusionhud::mwb {
    void Install();
    void SampleMode(bool automatic, bool hold, float seconds);
    void Drawing(bool active);
    void Apply(fusionui::screens::hud::Frame& frame);
    void DrawCheck(unsigned color);
}
