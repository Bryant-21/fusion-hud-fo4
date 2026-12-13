#pragma once
#include "fusionui/fo4/Hud.h"
#include "fusionui/fo76/Stage.h"

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include "fusionhud/Hud.h"

namespace fusionui::fo76::hud {
    using fusionui::screens::hud::Palette;
    using fusionui::screens::hud::Health;
    using fusionui::screens::hud::Effect;
    using fusionui::screens::hud::IconRun;
    using fusionui::screens::hud::ConditionLook;
    using fusionui::screens::hud::ConditionMeter;
    using fusionui::screens::hud::Right;
    using fusionui::screens::hud::CompassMarker;
    using fusionui::screens::hud::Compass;
    using fusionui::screens::hud::Objective;
    using fusionui::screens::hud::ObjectiveState;
    using fusionui::screens::hud::Quest;
    using fusionui::screens::hud::Resistance;
    using fusionui::screens::hud::StealthLevel;
    using fusionui::screens::hud::Stealth;
    using fusionui::screens::hud::Enemy;
    using fusionui::screens::hud::Crit;
    using fusionui::screens::hud::Magicka;
    using fusionui::screens::hud::Encounter;
    using fusionui::screens::hud::Experience;
    using fusionui::screens::hud::Hold;
    using fusionui::screens::hud::Fades;
    using fusionui::screens::hud::Frame;
    void Draw(const Frame& frame, const Palette& palette = {});
    void HealthGroup(const Health& health, const Palette& palette, float alpha, const Fades& fades = {});
    void RightGroup(const Right& right, const Palette& palette, float alpha, const Fades& fades = {});
    void CompassGroup(const Compass& compass, const Palette& palette, float alpha, bool insideArea = false, bool powerArmor = false,
                      float areaAge = -1.0F);
    void QuestTracker(const std::vector<Quest>& quests, const Palette& palette, float alpha);
    // `stealth`: the stealth brackets show under the meter, so the details go below them.
    void EnemyGroup(const Enemy& enemy, const Palette& palette, float alpha, bool stealth = false);
    // `drop` moves it down, under the target's vehicle bar.
    void StealthBrackets(const Stealth& stealth, const Palette& palette, float alpha, float drop = 0);
    void MagickaBar(const Magicka& magicka, const Palette& palette, float alpha);
    void CritMeter(const Crit& crit, const Palette& palette, float alpha);
    void EncounterBar(const Encounter& encounter, const Palette& palette, float alpha, int row = 0);
    void ExperienceMeter(const Experience& xp, const Palette& palette, float alpha);
    void HoldPrompt(const Hold& hold, const Palette& palette, float alpha);
}
