#pragma once
#include "fusionhud/Hud.h"
#include "fusionhud/HudExtras.h"

namespace fusionui::styles::pipboy3000 {
    using namespace fusionui::screens::hud;
    void Draw(const Frame&, const Palette&);
    void HealthGroup(const Health&, const Palette&, float, const Fades& = {});
    void RightGroup(const Right&, const Palette&, float, const Fades& = {});
    void CompassGroup(const Compass&, const Palette&, float, bool, bool, float);
    void QuestTracker(const std::vector<Quest>&, const Palette&, float);
    void EnemyGroup(const Enemy&, const Palette&, float, float lift = 0);
    void StealthBrackets(const Stealth&, const Palette&, float);
    void MagickaBar(const Magicka&, const Palette&, float);
    void CritMeter(const Crit&, const Palette&, float, float lift = 0);
    void EncounterBar(const Encounter&, const Palette&, float, int row = 0);
    void ExperienceMeter(const Experience&, const Palette&, float);
    void HoldPrompt(const Hold&, const Palette&, float);
    void CrosshairGroup(const Crosshair&, const Palette&, float);
}
