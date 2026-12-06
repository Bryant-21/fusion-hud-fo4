#pragma once
// Ages are seconds since the item appeared; the timing below is read from each movie's timeline (30 fps).
#include "styles/fo76/Hud.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "fusionhud/HudExtras.h"
#include "fusionhud/HudOverlays.h"

namespace fusionui::fo76::hud {
    using fusionui::screens::hud::kReputationHold;
    using fusionui::screens::hud::kReputationLevelUp;
    using fusionui::screens::hud::kRadioRollOff;
    using fusionui::screens::hud::kRadioLinger;
    using fusionui::screens::hud::kCasinoLife;
    using fusionui::screens::hud::kFanfareLife;
    using fusionui::screens::hud::kReputationTiers;
    using fusionui::screens::hud::ReputationUpdate;
    using fusionui::screens::hud::kReputationFade;
    using fusionui::screens::hud::ReputationTween;
    using fusionui::screens::hud::ReputationLife;
    using fusionui::screens::hud::ReputationFill;
    using fusionui::screens::hud::ReputationFace;
    using fusionui::screens::hud::LevelUpGlow;
    using fusionui::screens::hud::LevelUpArrow;
    using fusionui::screens::hud::LevelUpArrows;
    using fusionui::screens::hud::RadioFlyout;
    using fusionui::screens::hud::kRadioRollOn;
    using fusionui::screens::hud::RadioPose;
    using fusionui::screens::hud::RadioFlyoutPose;
    using fusionui::screens::hud::CasinoResult;
    using fusionui::screens::hud::kCasinoFadeOut;
    using fusionui::screens::hud::RouletteSpin;
    using fusionui::screens::hud::CasinoReveal;
    using fusionui::screens::hud::CasinoFanfare;
    using fusionui::screens::hud::kFanfareFadeOut;
    using fusionui::screens::hud::FanfareArtScale;
    using fusionui::screens::hud::SlotReel;
    using fusionui::screens::hud::SlotReelAt;
    using fusionui::screens::hud::VatsPart;
    using fusionui::screens::hud::VatsOverlay;
    using fusionui::screens::hud::VatsLayout;
    using fusionui::screens::hud::VatsPulse;
    void ReputationMeter(const ReputationUpdate& update, const Palette& palette, float alpha);
    void RadioFlyoutPanel(const RadioFlyout& radio, const Palette& palette, float alpha);
    void CasinoWidget(const CasinoResult& result, const Palette& palette, float alpha);
    void CasinoFanfareBurst(const CasinoFanfare& fanfare, const Palette& palette, float alpha);
    void VatsLabels(const VatsOverlay& vats, const Palette& palette, float alpha);
    using fusionui::screens::hud::Messages;
    using fusionui::screens::hud::LocationName;
    void MessageList(const Messages& messages, const Palette& palette, float alpha);
    void LocationText(const LocationName& location, const Palette& palette, float alpha);
    using fusionui::screens::hud::Subtitle;
    void SubtitleText(const Subtitle& subtitle, const Palette& palette, float alpha);
    using fusionui::screens::hud::VaultBoySlot;
    void VaultBoyFrame(const VaultBoySlot& slot, const Palette& palette, float alpha);
    using fusionui::screens::hud::FatigueWarning;
    using fusionui::screens::hud::Flashlight;
    using fusionui::screens::hud::Tutorial;
    void FatigueGain(const FatigueWarning& fatigue, const Palette& palette, float alpha);
    void FlashlightIndicator(const Flashlight& light, const Palette& palette, float alpha);
    using fusionui::screens::hud::PowerArmorWarning;
    using fusionui::screens::hud::FusionCore;
    void FusionCoreGauge(const FusionCore& core, const Palette& palette, float alpha);
    void PowerArmorWarningPlate(const PowerArmorWarning& warning, const Palette& palette, float alpha);
    void TutorialPopup(const Tutorial& tutorial, const Palette& palette, float alpha);
}
