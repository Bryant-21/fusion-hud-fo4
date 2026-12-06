#pragma once
#include "fusionhud/HudExtras.h"
#include "fusionhud/HudOverlays.h"

namespace fusionui::styles::overlays {
    using namespace fusionui::screens::hud;
    void DamageNumbers(std::span<const DamageNumber>, float alpha);
    void Nameplates(std::span<const Nameplate>, const Palette&, float alpha);
    void WorldMarkers(std::span<const WorldMarker>, const Palette&, float alpha);
    void ExplosiveWarnings(std::span<const ExplosiveWarning>, const Palette&, float alpha);
    void DpadPopupGroup(const DpadPopup&, const Palette&, float alpha);
    void PowerArmorWarningPlate(const PowerArmorWarning&, const Palette&, float alpha);
    void RewardBanner(const Reward&, const Palette&, float alpha);
    void CurrencyFlyout(const CurrencyUpdate&, float alpha);
    void ChallengeUpdate(const ChallengeProgress&, float alpha);
    void ChallengeComplete(const ChallengeDone&, float alpha);
    void TeamRows(std::span<const TeamMember>, const Palette&, float alpha, const TeamLook&);
    void RevivePrompt(const Revive&, float alpha);
    void CampHintBanner(const CampHint&, const Palette&, float alpha);
    void PromptPanelOverlay(const PromptPanel&, const Palette&, float alpha);
    void ReputationMeter(const ReputationUpdate&, const Palette&, float alpha);
    void RadioFlyoutPanel(const RadioFlyout&, const Palette&, float alpha);
    void CasinoWidget(const CasinoResult&, const Palette&, float alpha);
    void CasinoFanfareBurst(const CasinoFanfare&, const Palette&, float alpha);
    void VatsLabels(const VatsOverlay&, const Palette&, float alpha);
    void MessageList(const Messages&, const Palette&, float alpha);
    void LocationText(const LocationName&, const Palette&, float alpha);
    void SubtitleText(const Subtitle&, const Palette&, float alpha);
    void VaultBoyFrame(const VaultBoySlot&, const Palette&, float alpha);
    // styles/common/Widgets.cpp
    void FatigueGain(const FatigueWarning&, const Palette&, float alpha);
    void FlashlightIndicator(const Flashlight&, const Palette&, float alpha);
    void FusionCoreGauge(const FusionCore&, const Palette&, float alpha);
    void TutorialPopup(const Tutorial&, const Palette&, float alpha);
}
