#pragma once

#include "fusionui/screens/IconRun.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace fusionui::screens::hud { struct Right; }

namespace fusionhud::statushud {
void PreviewEquipment(fusionui::screens::hud::Right& right);
void Install();
void BeforeLoad();
void AfterLoad();
// The FusionHUD:Needs Papyrus functions; call from F4SEPlugin_Load.
void RegisterScript();
bool IsReady();
// Providers' rewards show (FUSIONHUD_Api::rewardsShown). Any thread.
bool RewardsShown();
// FO4's quest clip carries the quest notices, so a provider's own quest notice only lends its wording. Any thread.
bool StockQuestNotices();
// The overlay draws the HUD's message list this frame. Any thread.
bool DrawsMessages();
// The overlay draws the AP bar this frame, through a scope too. Any thread.
bool DrawsAp();
// The Pip-Boy, or a conversation with no menu over it: the compass is hidden but HUDMenu's notification group and
// subtitles stay up. Any thread.
bool NoticesOverMenu();
std::string FloatingObjectiveText(std::uint32_t handle);
// Any thread.
bool MainQuestTarget(std::uint32_t handle);
// The first tracked objective on a quest target (or a door on the path to it) and how many tracked objectives share it.
struct CompassObjective {
    std::string text;
    int count{};
};
CompassObjective CompassObjectiveFor(std::uint32_t handle);
// [Compass] bEnabled, the master switch of every compass option below: quest and location distances. Any thread.
bool AdvancedCompass();
// [Compass] bQuestLabels: the tracked objective's text (and "+N") over quest markers. Any thread.
bool CompassQuestLabels();
// [Compass] bEnemyDistance / bEnemyNames / bEnemyLevels: any of them on, so hostiles' markers need their actor stamped. Any thread.
bool CompassEnemyLabels();
// [Compass] bPowerArmor: the last used power armor on the compass (FO4's bShowPowerArmorCompassMarker). Any thread.
bool CompassPowerArmor();
// [Compass] bLocationNames: map marker names ("???" undiscovered) on the compass. Any thread.
bool CompassLocationNames();
// The Contextual HUD's alpha for the hotkey hint bar: 1 while it is off, over menus and without the native HUD. Any thread.
float HintBarAlpha();
// [General] iShadowOpacity as 0..1: the FO4 style's drop shadow strength (1 = vanilla). Any thread.
float ShadowOpacity();
// [DamageNumbers] sColor = "red": damage numbers in the game's warning colour instead of the HUD colour. Any thread.
bool RedDamageNumbers();
// [DamageNumbers] sAnimation = "bounce": numbers are thrown off the hit and fall instead of rising. Any thread.
bool BounceDamageNumbers();
// [DamageNumbers] fScale, 0.5..3. Any thread.
float DamageNumberScale();
// [WorldMarkers] fQuestDistance in game units; 0 = the game's own. Any thread.
float QuestMarkerDistance();
// The team rows that draw a weapon; the next sample renders those actors' equipped weapons. Any thread.
void TeamWeaponsWanted(std::span<const std::uint32_t> actors);
// The side render of a wanted actor's equipped weapon; empty while unarmed or not rendered yet. Any thread.
std::vector<fusionui::screens::hud::IconRun> TeamWeapon(std::uint32_t actor);
}
