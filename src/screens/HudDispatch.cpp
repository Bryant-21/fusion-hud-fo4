#include "fusionui/Common.h"
#include "fusionui/screens/Style.h"
#include "screens/Fallback.h"
#include "core/OverlayStyles.h"
#include "styles/fo76/Hud.h"
#include "styles/fo4/Hud.h"
#include "styles/skyrim/Hud.h"
#include "styles/starfield/Hud.h"
#include "styles/pipboy3000/Hud.h"
#include "styles/fo76/HudExtras.h"
#include "styles/fo76/HudOverlays.h"
#include "styles/common/Overlays.h"
#include "styles/common/HudLoot.h"
#include "styles/HudHitMarkers.h"
#include "styles/WeaponPart.h"
#include "styles/fo76/HudDraw.h"
#include "inspect/core/Card.h"
#include "fusionframework/Translations.h"

namespace fusionui::screens::hud {
    using detail::Fallback;
    using detail::NativeGameStyle;

    static void WeaponDetails(std::string_view label, ImU32 ink, float alpha) {
        if (label.empty() || alpha <= 0) return;
        fusionhud::weaponlayout::Part details(fusionhud::weaponlayout::Slot::Details);
        fo4::hud::Anchor(fo4::hud::Edge::Right);
        const auto stage = fo4::CurrentStage();
        const auto unit = stage.h / 1080.F;
        namespace draw = fo76::hud::draw;
        const auto width = draw::CapsWidth(16 * unit, label, true);
        const auto size = 16 * unit * std::min(1.F, 470 * unit / std::max(1.F, width));
        const auto color = (ink & ~IM_COL32_A_MASK) | (static_cast<ImU32>(255 * std::clamp(alpha, 0.F, 1.F)) << IM_COL32_A_SHIFT);
        draw::Caps(stage.w - 82 * unit, 764 * unit, size, label, color, true, fo4::Align::Right, 0.F, draw::kDrop);
    }

    void Draw(const Frame& frame, const Palette& palette) {
        [&] {
            if (modern::theme::CurrentAppearance().family == modern::theme::Family::Fallout4)
                return fusionui::styles::fo4::Draw(frame, palette);
            if (modern::theme::CurrentAppearance().family == modern::theme::Family::Skyrim)
                return fusionui::styles::skyrim::Draw(frame, palette);
            if (modern::theme::CurrentAppearance().family == modern::theme::Family::Starfield)
                return fusionui::styles::starfield::Draw(frame, palette);
            if (const auto family = modern::theme::CurrentAppearance().family;
                family == modern::theme::Family::Fallout3 || family == modern::theme::Family::NewVegas)
                return fusionui::styles::pipboy3000::Draw(frame, palette);
            Fallback("HUD");
            fusionui::fo76::hud::Draw(frame, palette);
        }();
        if (frame.right.ammo && !frame.powerArmor)
            WeaponDetails(frame.right.weaponLabel, palette.hud, frame.alpha * frame.fades.ammo);
        if (frame.fusionCore) FusionCoreGauge(*frame.fusionCore, palette, frame.alpha);
    }

    void FusionCoreGauge(const FusionCore& core, const Palette& palette, float alpha) {
        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::FusionCore);
        if (NativeGameStyle()) return styles::overlays::FusionCoreGauge(core, palette, alpha);
        Fallback("Fusion core");
        fusionui::fo76::hud::FusionCoreGauge(core, palette, alpha);
    }

    void HealthGroup(const Health& health, const Palette& palette, float alpha, const Fades& fades) {
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Fallout4)
            return fusionui::styles::fo4::HealthGroup(health, palette, alpha, fades);
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Skyrim)
            return fusionui::styles::skyrim::HealthGroup(health, palette, alpha, fades);
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Starfield)
            return fusionui::styles::starfield::HealthGroup(health, palette, alpha, fades);
        if (const auto family = modern::theme::CurrentAppearance().family;
            family == modern::theme::Family::Fallout3 || family == modern::theme::Family::NewVegas)
            return fusionui::styles::pipboy3000::HealthGroup(health, palette, alpha, fades);
        Fallback("HUD");
        fusionui::fo76::hud::HealthGroup(health, palette, alpha, fades);
    }

    void RightGroup(const Right& right, const Palette& palette, float alpha, const Fades& fades) {
        if (fusionhud::weaponlayout::Current().editing) WeaponDetails("10mm  /  " +
            fusionhud::inspect::StatLabel(fusionhud::inspect::FireModeKey({}), fusionframework::translations::Translate), palette.hud, alpha);
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Fallout4)
            return fusionui::styles::fo4::RightGroup(right, palette, alpha, fades);
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Skyrim)
            return fusionui::styles::skyrim::RightGroup(right, palette, alpha, fades);
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Starfield)
            return fusionui::styles::starfield::RightGroup(right, palette, alpha, fades);
        if (const auto family = modern::theme::CurrentAppearance().family;
            family == modern::theme::Family::Fallout3 || family == modern::theme::Family::NewVegas)
            return fusionui::styles::pipboy3000::RightGroup(right, palette, alpha, fades);
        Fallback("HUD");
        fusionui::fo76::hud::RightGroup(right, palette, alpha, fades);
    }

    void CompassGroup(const Compass& compass, const Palette& palette, float alpha, bool insideArea, bool powerArmor, float areaAge) {
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Fallout4)
            return fusionui::styles::fo4::CompassGroup(compass, palette, alpha, insideArea, powerArmor, areaAge);
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Skyrim)
            return fusionui::styles::skyrim::CompassGroup(compass, palette, alpha, insideArea, powerArmor, areaAge);
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Starfield)
            return fusionui::styles::starfield::CompassGroup(compass, palette, alpha, insideArea, powerArmor, areaAge);
        if (const auto family = modern::theme::CurrentAppearance().family;
            family == modern::theme::Family::Fallout3 || family == modern::theme::Family::NewVegas)
            return fusionui::styles::pipboy3000::CompassGroup(compass, palette, alpha, insideArea, powerArmor, areaAge);
        Fallback("HUD");
        fusionui::fo76::hud::CompassGroup(compass, palette, alpha, insideArea, powerArmor, areaAge);
    }

    void QuestTracker(const std::vector<Quest>& quests, const Palette& palette, float alpha) {
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Fallout4)
            return fusionui::styles::fo4::QuestTracker(quests, palette, alpha);
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Skyrim)
            return fusionui::styles::skyrim::QuestTracker(quests, palette, alpha);
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Starfield)
            return fusionui::styles::starfield::QuestTracker(quests, palette, alpha);
        if (const auto family = modern::theme::CurrentAppearance().family;
            family == modern::theme::Family::Fallout3 || family == modern::theme::Family::NewVegas)
            return fusionui::styles::pipboy3000::QuestTracker(quests, palette, alpha);
        Fallback("HUD");
        fusionui::fo76::hud::QuestTracker(quests, palette, alpha);
    }

    void EnemyGroup(const Enemy& enemy, const Palette& palette, float alpha) {
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Fallout4)
            return fusionui::styles::fo4::EnemyGroup(enemy, palette, alpha);
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Skyrim)
            return fusionui::styles::skyrim::EnemyGroup(enemy, palette, alpha);
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Starfield)
            return fusionui::styles::starfield::EnemyGroup(enemy, palette, alpha);
        if (const auto family = modern::theme::CurrentAppearance().family;
            family == modern::theme::Family::Fallout3 || family == modern::theme::Family::NewVegas)
            return fusionui::styles::pipboy3000::EnemyGroup(enemy, palette, alpha);
        Fallback("HUD");
        fusionui::fo76::hud::EnemyGroup(enemy, palette, alpha);
    }

    void StealthBrackets(const Stealth& stealth, const Palette& palette, float alpha) {
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Fallout4)
            return fusionui::styles::fo4::StealthBrackets(stealth, palette, alpha);
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Skyrim)
            return fusionui::styles::skyrim::StealthBrackets(stealth, palette, alpha);
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Starfield)
            return fusionui::styles::starfield::StealthBrackets(stealth, palette, alpha);
        if (const auto family = modern::theme::CurrentAppearance().family;
            family == modern::theme::Family::Fallout3 || family == modern::theme::Family::NewVegas)
            return fusionui::styles::pipboy3000::StealthBrackets(stealth, palette, alpha);
        Fallback("HUD");
        fusionui::fo76::hud::StealthBrackets(stealth, palette, alpha);
    }

    void MagickaBar(const Magicka& magicka, const Palette& palette, float alpha) {
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Fallout4)
            return fusionui::styles::fo4::MagickaBar(magicka, palette, alpha);
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Skyrim)
            return fusionui::styles::skyrim::MagickaBar(magicka, palette, alpha);
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Starfield)
            return fusionui::styles::starfield::MagickaBar(magicka, palette, alpha);
        if (const auto family = modern::theme::CurrentAppearance().family;
            family == modern::theme::Family::Fallout3 || family == modern::theme::Family::NewVegas)
            return fusionui::styles::pipboy3000::MagickaBar(magicka, palette, alpha);
        Fallback("HUD");
        fusionui::fo76::hud::MagickaBar(magicka, palette, alpha);
    }

    void CritMeter(const Crit& crit, const Palette& palette, float alpha) {
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Fallout4)
            return fusionui::styles::fo4::CritMeter(crit, palette, alpha);
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Skyrim)
            return fusionui::styles::skyrim::CritMeter(crit, palette, alpha);
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Starfield)
            return fusionui::styles::starfield::CritMeter(crit, palette, alpha);
        if (const auto family = modern::theme::CurrentAppearance().family;
            family == modern::theme::Family::Fallout3 || family == modern::theme::Family::NewVegas)
            return fusionui::styles::pipboy3000::CritMeter(crit, palette, alpha);
        Fallback("HUD");
        fusionui::fo76::hud::CritMeter(crit, palette, alpha);
    }

    void EncounterBar(const Encounter& encounter, const Palette& palette, float alpha) {
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Fallout4)
            return fusionui::styles::fo4::EncounterBar(encounter, palette, alpha);
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Skyrim)
            return fusionui::styles::skyrim::EncounterBar(encounter, palette, alpha);
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Starfield)
            return fusionui::styles::starfield::EncounterBar(encounter, palette, alpha);
        if (const auto family = modern::theme::CurrentAppearance().family;
            family == modern::theme::Family::Fallout3 || family == modern::theme::Family::NewVegas)
            return fusionui::styles::pipboy3000::EncounterBar(encounter, palette, alpha);
        Fallback("HUD");
        fusionui::fo76::hud::EncounterBar(encounter, palette, alpha);
    }

    void ExperienceMeter(const Experience& xp, const Palette& palette, float alpha) {
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Fallout4)
            return fusionui::styles::fo4::ExperienceMeter(xp, palette, alpha);
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Skyrim)
            return fusionui::styles::skyrim::ExperienceMeter(xp, palette, alpha);
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Starfield)
            return fusionui::styles::starfield::ExperienceMeter(xp, palette, alpha);
        if (const auto family = modern::theme::CurrentAppearance().family;
            family == modern::theme::Family::Fallout3 || family == modern::theme::Family::NewVegas)
            return fusionui::styles::pipboy3000::ExperienceMeter(xp, palette, alpha);
        Fallback("HUD");
        fusionui::fo76::hud::ExperienceMeter(xp, palette, alpha);
    }

    void HoldPrompt(const Hold& hold, const Palette& palette, float alpha) {
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Fallout4)
            return fusionui::styles::fo4::HoldPrompt(hold, palette, alpha);
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Skyrim)
            return fusionui::styles::skyrim::HoldPrompt(hold, palette, alpha);
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Starfield)
            return fusionui::styles::starfield::HoldPrompt(hold, palette, alpha);
        if (const auto family = modern::theme::CurrentAppearance().family;
            family == modern::theme::Family::Fallout3 || family == modern::theme::Family::NewVegas)
            return fusionui::styles::pipboy3000::HoldPrompt(hold, palette, alpha);
        Fallback("HUD");
        fusionui::fo76::hud::HoldPrompt(hold, palette, alpha);
    }

    void DamageNumbers(std::span<const DamageNumber> numbers, float alpha) {
        if (NativeGameStyle()) return styles::overlays::DamageNumbers(numbers, alpha);
        Fallback("Damage numbers");
        fusionui::fo76::hud::DamageNumbers(numbers, alpha);
    }

    void Nameplates(std::span<const Nameplate> plates, const Palette& palette, float alpha) {
        if (NativeGameStyle()) return styles::overlays::Nameplates(plates, palette, alpha);
        Fallback("Nameplates");
        fusionui::fo76::hud::Nameplates(plates, palette, alpha);
    }

    void WorldMarkers(std::span<const WorldMarker> markers, const Palette& palette, float alpha) {
        if (NativeGameStyle()) return styles::overlays::WorldMarkers(markers, palette, alpha);
        Fallback("World markers");
        fusionui::fo76::hud::WorldMarkers(markers, palette, alpha);
    }

    namespace {
        void StyleCrosshair(const Crosshair& crosshair, const Palette& palette, float alpha, std::string_view pack) {
        if (pack == "fo4") return fusionui::styles::fo4::CrosshairGroup(crosshair, palette, alpha);
        if (pack == "skyrim") return fusionui::styles::skyrim::CrosshairGroup(crosshair, palette, alpha);
        if (pack == "starfield") return fusionui::styles::starfield::CrosshairGroup(crosshair, palette, alpha);
        if (pack == "fnv") return fusionui::styles::pipboy3000::CrosshairGroup(crosshair, palette, alpha);
        if (pack.empty()) Fallback("Crosshair");
        fusionui::fo76::hud::CrosshairGroup(crosshair, palette, alpha);
        }
    }

    void CrosshairGroup(const Crosshair& crosshair, const Palette& palette, float alpha) {
        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Crosshair);
        constexpr auto kStandard = static_cast<std::size_t>(Reticle::Standard);
        const auto pack = core::hud::CrosshairPack(static_cast<core::hud::CrosshairSet>(crosshair.set),
                                                   modern::theme::FamilyPack(modern::theme::CurrentAppearance().family));
        // The weapon's crosshair in the set's art stands in for Standard unless one is named; the Modern style has no
        // art of its own and uses the fo76 art.
        if (const auto key = core::hud::WeaponReticleKey(crosshair.weapon, pack.empty() ? "fo76" : pack);
            !key.empty() && crosshair.overrides[kStandard].empty()) {
            auto armed = crosshair;
            armed.overrides[kStandard] = key;
            StyleCrosshair(armed, palette, alpha, pack);
        } else {
            StyleCrosshair(crosshair, palette, alpha, pack);
        }
        styles::hudDraw::HitMarkers(crosshair, palette, alpha);
    }

    void ExplosiveWarnings(std::span<const ExplosiveWarning> warnings, const Palette& palette, float alpha) {
        if (NativeGameStyle()) return styles::overlays::ExplosiveWarnings(warnings, palette, alpha);
        Fallback("Explosive warnings");
        fusionui::fo76::hud::ExplosiveWarnings(warnings, palette, alpha);
    }

    void DpadPopupGroup(const DpadPopup& popup, const Palette& palette, float alpha) {
        if (NativeGameStyle()) return styles::overlays::DpadPopupGroup(popup, palette, alpha);
        Fallback("D-pad popup");
        fusionui::fo76::hud::DpadPopupGroup(popup, palette, alpha);
    }

    float RewardLife(const Reward& reward) {
        return RewardLife(reward, modern::theme::CurrentAppearance().family);
    }

    float RewardLife(const Reward& reward, modern::theme::Family family) {
        return core::hud::styles::NoticeLife(reward, family).value_or(fusionui::fo76::hud::RewardLife(reward));
    }

    void RewardBanner(const Reward& reward, const Palette& palette, float alpha) {
        if (reward.movieAlpha >= 0) alpha *= reward.movieAlpha;
        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Notifications);
        const bool found = reward.kind == RewardKind::Legendary;  // one compact card, dressed for each style
        if (NativeGameStyle() && !found) return styles::overlays::RewardBanner(reward, palette, alpha);
        if (!found) Fallback("Rewards");
        fusionui::fo76::hud::RewardBanner(reward, palette, alpha);
    }

    std::optional<std::array<float, 4>> RewardModelBox() {
        const auto& slot = fusionui::common::ContextSlot<core::hud::styles::FoundItemSlot>();
        return slot.frame == ImGui::GetFrameCount() ? std::optional{slot.box} : std::nullopt;
    }

    void CurrencyFlyout(const CurrencyUpdate& update, float alpha) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Currency);
        if (NativeGameStyle()) return styles::overlays::CurrencyFlyout(update, alpha);
        Fallback("Currency");
        fusionui::fo76::hud::CurrencyFlyout(update, alpha);
    }

    float ChallengeFlyoutLife() {
        return fusionui::fo76::hud::ChallengeFlyoutLife();
    }

    void ChallengeUpdate(const ChallengeProgress& progress, float alpha) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Challenges);
        if (NativeGameStyle()) return styles::overlays::ChallengeUpdate(progress, alpha);
        Fallback("Challenges");
        fusionui::fo76::hud::ChallengeUpdate(progress, alpha);
    }

    void ChallengeComplete(const ChallengeDone& done, float alpha) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Challenges);
        if (NativeGameStyle()) return styles::overlays::ChallengeComplete(done, alpha);
        Fallback("Challenges");
        fusionui::fo76::hud::ChallengeComplete(done, alpha);
    }

    void TeamRows(std::span<const TeamMember> team, const Palette& palette, float alpha, const TeamLook& look) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Team);
        if (NativeGameStyle()) return styles::overlays::TeamRows(team, palette, alpha, look);
        Fallback("Team");
        fusionui::fo76::hud::TeamRows(team, palette, alpha, look);
    }

    void RevivePrompt(const Revive& revive, float alpha) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Revive);
        if (NativeGameStyle()) return styles::overlays::RevivePrompt(revive, alpha);
        Fallback("Revive");
        fusionui::fo76::hud::RevivePrompt(revive, alpha);
    }

    void PromptPanelOverlay(const PromptPanel& panel, const Palette& palette, float alpha) {
        if (NativeGameStyle()) return styles::overlays::PromptPanelOverlay(panel, palette, alpha);
        Fallback("Prompts");
        fusionui::fo76::hud::PromptPanelOverlay(panel, palette, alpha);
    }

    void QuickLootPanel(const QuickLoot& loot, const Palette& colors, float alpha) {
        auto palette = colors;
        if (loot.crime) palette.hud = WarningInk(palette);
        // FO4 shows a workbench's prompt through quick loot with no list: it goes where the other activate prompts do.
        if (!loot.framed && loot.rows.empty()) {
            Hold prompt{.title = loot.title, .progress = -1, .crime = loot.crime};
            if (!loot.hints.empty()) {
                prompt.key = loot.hints[0].key;
                prompt.action = loot.hints[0].label;
                prompt.pad = loot.hints[0].pad;
            }
            for (std::size_t i = 1; i < loot.hints.size(); ++i) prompt.extra.push_back({loot.hints[i].key, loot.hints[i].label, loot.hints[i].pad});
            return HoldPrompt(prompt, palette, alpha);
        }
        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Loot);
        if (NativeGameStyle()) return styles::inventory::QuickLootPanel(loot, palette, alpha);
        Fallback("Quick loot");
        fusionui::fo76::hud::QuickLootPanel(loot, palette, alpha);
    }

    void ItemHoverDetails(const ItemHover& item, const Palette& palette, float alpha) {

        fusionhud::weaponlayout::Part part(fusionhud::weaponlayout::Slot::ItemCard, fusionui::fo4::hud::Edge::Center);
        if (NativeGameStyle()) return styles::inventory::ItemHoverDetails(item, palette, alpha);
        Fallback("Item hover");
        fusionui::fo76::hud::ItemHoverDetails(item, palette, alpha);
    }

    void CampHintBanner(const CampHint& hint, const Palette& palette, float alpha) {
        if (NativeGameStyle()) return styles::overlays::CampHintBanner(hint, palette, alpha);
        Fallback("C.A.M.P. hint");
        fusionui::fo76::hud::CampHintBanner(hint, palette, alpha);
    }

    void ReputationMeter(const ReputationUpdate& update, const Palette& palette, float alpha) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Notifications);
        if (NativeGameStyle()) return styles::overlays::ReputationMeter(update, palette, alpha);
        Fallback("Reputation");
        fusionui::fo76::hud::ReputationMeter(update, palette, alpha);
    }

    void RadioFlyoutPanel(const RadioFlyout& radio, const Palette& palette, float alpha) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Notifications);
        if (NativeGameStyle()) return styles::overlays::RadioFlyoutPanel(radio, palette, alpha);
        Fallback("Radio");
        fusionui::fo76::hud::RadioFlyoutPanel(radio, palette, alpha);
    }

    void CasinoWidget(const CasinoResult& result, const Palette& palette, float alpha) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Notifications);
        if (NativeGameStyle()) return styles::overlays::CasinoWidget(result, palette, alpha);
        Fallback("Casino");
        fusionui::fo76::hud::CasinoWidget(result, palette, alpha);
    }

    void CasinoFanfareBurst(const CasinoFanfare& fanfare, const Palette& palette, float alpha) {

        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Notifications);
        if (NativeGameStyle()) return styles::overlays::CasinoFanfareBurst(fanfare, palette, alpha);
        Fallback("Casino");
        fusionui::fo76::hud::CasinoFanfareBurst(fanfare, palette, alpha);
    }

    void MessageList(const Messages& messages, const Palette& palette, float alpha) {
        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Messages);
        if (NativeGameStyle()) return styles::overlays::MessageList(messages, palette, alpha);
        Fallback("Messages");
        fusionui::fo76::hud::MessageList(messages, palette, alpha);
    }

    void LocationText(const LocationName& location, const Palette& palette, float alpha) {
        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Location);
        if (NativeGameStyle()) return styles::overlays::LocationText(location, palette, alpha);
        Fallback("Location");
        fusionui::fo76::hud::LocationText(location, palette, alpha);
    }

    void SubtitleText(const Subtitle& subtitle, const Palette& palette, float alpha) {
        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Subtitles);
        if (NativeGameStyle()) return styles::overlays::SubtitleText(subtitle, palette, alpha);
        Fallback("Subtitles");
        fusionui::fo76::hud::SubtitleText(subtitle, palette, alpha);
    }

    std::optional<std::array<float, 4>> LevelUpMovieBox() {
        const auto& slot = fusionui::common::ContextSlot<core::hud::styles::LevelUpMovieSlot>();
        return slot.frame == ImGui::GetFrameCount() ? std::optional{slot.box} : std::nullopt;
    }

    void VaultBoyFrame(const VaultBoySlot& slot, const Palette& palette, float alpha) {
        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::VaultBoy);
        if (NativeGameStyle()) return styles::overlays::VaultBoyFrame(slot, palette, alpha);
        Fallback("Vault Boy");
        fusionui::fo76::hud::VaultBoyFrame(slot, palette, alpha);
    }

    void FatigueGain(const FatigueWarning& fatigue, const Palette& palette, float alpha) {
        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Fatigue);
        if (NativeGameStyle()) return styles::overlays::FatigueGain(fatigue, palette, alpha);
        Fallback("Fatigue");
        fusionui::fo76::hud::FatigueGain(fatigue, palette, alpha);
    }

    void FlashlightIndicator(const Flashlight& light, const Palette& palette, float alpha) {
        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Flashlight);
        if (NativeGameStyle()) return styles::overlays::FlashlightIndicator(light, palette, alpha);
        Fallback("Flashlight");
        fusionui::fo76::hud::FlashlightIndicator(light, palette, alpha);
    }

    void PowerArmorWarningPlate(const PowerArmorWarning& warning, const Palette& palette, float alpha) {
        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::PowerArmorWarning);
        if (NativeGameStyle()) return styles::overlays::PowerArmorWarningPlate(warning, palette, alpha);
        Fallback("Power armor warning");
        fusionui::fo76::hud::PowerArmorWarningPlate(warning, palette, alpha);
    }

    void TutorialPopup(const Tutorial& tutorial, const Palette& palette, float alpha) {
        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Tutorial);
        if (NativeGameStyle()) return styles::overlays::TutorialPopup(tutorial, palette, alpha);
        Fallback("Tutorial");
        fusionui::fo76::hud::TutorialPopup(tutorial, palette, alpha);
    }

    void VatsLabels(const VatsOverlay& vats, const Palette& palette, float alpha) {
        if (NativeGameStyle()) return styles::overlays::VatsLabels(vats, palette, alpha);
        Fallback("VATS");
        fusionui::fo76::hud::VatsLabels(vats, palette, alpha);
    }
}
