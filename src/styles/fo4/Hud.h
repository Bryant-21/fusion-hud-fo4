#pragma once
#include "fusionhud/Hud.h"
#include "fusionhud/HudExtras.h"
#include "styles/HudDraw.h"

namespace fusionui::styles::fo4 {
    using namespace fusionui::screens::hud;
    // FO4's HUDGlass DROPSHADOW pass: a dark copy about a pixel down-right of every HUD pixel. `opacity` 1 is vanilla,
    // 0 draws none; text drops its own offset shadow; inert in other styles.
    class GlassShadow {
    public:
        explicit GlassShadow(float opacity = 1.0F);
        ~GlassShadow();
        GlassShadow(const GlassShadow&) = delete;
        GlassShadow& operator=(const GlassShadow&) = delete;

    private:
        bool active_{};
        float opacity_{};
        ImDrawList* list_{};
        ImDrawListSplitter splitter_;
        hudDraw::TextShadow text_{};
    };
    void Draw(const Frame&, const Palette&);
    void HealthGroup(const Health&, const Palette&, float alpha, const Fades& fades);
    void RightGroup(const Right&, const Palette&, float alpha, const Fades& fades);
    void CompassGroup(const Compass&, const Palette&, float alpha, bool insideArea, bool powerArmor, float areaAge);
    void CompassLabels(const Compass&, const Palette&, float alpha);
    void QuestTracker(const std::vector<Quest>&, const Palette&, float alpha);
    void EnemyGroup(const Enemy&, const Palette&, float alpha);
    void StealthBrackets(const Stealth&, const Palette&, float alpha);
    void MagickaBar(const Magicka&, const Palette&, float alpha);
    void CritMeter(const Crit&, const Palette&, float alpha);
    void EncounterBar(const Encounter&, const Palette&, float alpha, int row = 0, float drop = 0);
    void ExperienceMeter(const Experience&, const Palette&, float alpha);
    void HoldPrompt(const Hold&, const Palette&, float alpha);
    void CrosshairGroup(const Crosshair&, const Palette&, float alpha);
}
