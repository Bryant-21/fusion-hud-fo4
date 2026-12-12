#pragma once
// World-anchored models take stage points: project with HudGame.h's Project, then fo4::hud::ScreenToStage.
// Ages are seconds since the item appeared.
#include "styles/fo76/Hud.h"

#include <span>
#include <string_view>

#include "fusionhud/HudExtras.h"

namespace fusionui::fo76::hud {
    using fusionui::screens::hud::DamageNumber;
    using fusionui::screens::hud::Disposition;
    using fusionui::screens::hud::EncounterType;
    using fusionui::screens::hud::Nameplate;
    using fusionui::screens::hud::EncounterIcon;
    using fusionui::screens::hud::MarkerKind;
    using fusionui::screens::hud::MarkerType;
    using fusionui::screens::hud::WorldMarker;
    using fusionui::screens::hud::Reticle;
    using fusionui::screens::hud::Crosshair;
    using fusionui::screens::hud::Explosive;
    using fusionui::screens::hud::ExplosiveWarning;
    using fusionui::screens::hud::RewardKind;
    using fusionui::screens::hud::Reward;
    using fusionui::screens::hud::CurrencyUpdate;
    using fusionui::screens::hud::ChallengeProgress;
    using fusionui::screens::hud::ChallengeDone;
    using fusionui::screens::hud::TeamMember;
    using fusionui::screens::hud::TeamLook;
    using fusionui::screens::hud::Revive;
    using fusionui::screens::hud::LootRow;
    using fusionui::screens::hud::QuickLoot;
    using fusionui::screens::hud::ItemHover;
    using fusionui::screens::hud::LootComponents;
    using fusionui::screens::hud::DpadPopup;
    using fusionui::screens::hud::CampHint;
    using fusionui::screens::hud::PromptPanel;
    void DamageNumbers(std::span<const DamageNumber> numbers, float alpha);
    void Nameplates(std::span<const Nameplate> plates, const Palette& palette, float alpha);
    void WorldMarkers(std::span<const WorldMarker> markers, const Palette& palette, float alpha);
    void CrosshairGroup(const Crosshair& crosshair, const Palette& palette, float alpha);
    void ExplosiveWarnings(std::span<const ExplosiveWarning> warnings, const Palette& palette, float alpha);
    void DpadPopupGroup(const DpadPopup& popup, const Palette& palette, float alpha);
    float RewardLife(const Reward& reward);
    void RewardBanner(const Reward& reward, const Palette& palette, float alpha);
    void CurrencyFlyout(const CurrencyUpdate& update, float alpha);
    float ChallengeFlyoutLife();
    void ChallengeUpdate(const ChallengeProgress& progress, float alpha);
    void ChallengeComplete(const ChallengeDone& done, float alpha);
    void TeamRows(std::span<const TeamMember> team, const Palette& palette, float alpha, const TeamLook& look = {});
    void RevivePrompt(const Revive& revive, float alpha);
    void QuickLootPanel(const QuickLoot& loot, const Palette& palette, float alpha);
    void ItemHoverDetails(const ItemHover& item, const Palette& palette, float alpha);
    void CampHintBanner(const CampHint& hint, const Palette& palette, float alpha);
    void PromptPanelOverlay(const PromptPanel& panel, const Palette& palette, float alpha);
}
