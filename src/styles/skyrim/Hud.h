#pragma once
#include "fusionhud/Hud.h"
#include "fusionhud/HudExtras.h"

namespace fusionui::styles::skyrim {
    using namespace fusionui::screens::hud;
    void Draw(const Frame&, const Palette&);
    void HealthGroup(const Health&, const Palette&, float, const Fades& = {});
    void RightGroup(const Right&, const Palette&, float, const Fades& = {});
    void CompassGroup(const Compass&, const Palette&, float, bool, bool, float);
    void QuestTracker(const std::vector<Quest>&, const Palette&, float);
    void EnemyGroup(const Enemy&, const Palette&, float);
    void StealthBrackets(const Stealth&, const Palette&, float);
    void MagickaBar(const Magicka&, const Palette&, float, bool native = true);
    void CritMeter(const Crit&, const Palette&, float);
    void EncounterBar(const Encounter&, const Palette&, float);
    void ExperienceMeter(const Experience&, const Palette&, float);
    void HoldPrompt(const Hold&, const Palette&, float);
    void CrosshairGroup(const Crosshair&, const Palette&, float);
}
