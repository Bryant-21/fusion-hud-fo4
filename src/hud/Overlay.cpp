#include "pch.h"
#include "hud/Client.h"
#include "hud/Pull.h"
#include "hud/Overlay.h"
#include "hud/HudLayoutMenu.h"
#include "core/DamageNumberMotion.h"
#include "hud/DamageNumbers.h"
#include "hud/Nameplates.h"
#include "hud/HudRules.h"
#include "hud/StatusHud.h"
#include "hud/Mwb.h"
#include "hud/Style.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Common.h"
#include "core/HudElements.h"
#include "fusionui/Icons.h"
#include "fusionui/Texture.h"
#include "fusionui/fo4/Hud.h"
#include "fusionui/fo4/HudGame.h"
#include "fusionui/fo4/MenuRefs.h"
#include "fusionui/modern/Theme.h"
#include "styles/fo4/Hud.h"
#include "styles/fo76/ChallengeTimeline.h"
#include "workshop/Workshop.h"

#include <atomic>
#include <map>
#include <memory>
#include <mutex>

namespace fusionhud::overlay {
namespace {
namespace fo4hud = fusionui::fo4::hud;

std::mutex frameMutex;
struct PresentedFrame {
    hud::Frame model;
    std::optional<WorldPoint> enemyWorld;
};
// Only the render thread updates projected coordinates after publication.
std::shared_ptr<PresentedFrame> latest;
std::shared_ptr<const Extras> latestExtras;
// Counted in published HUD frames, not time: a screenshot or capture stalls Present for longer than any
// timeout, and the stock HUD came back for the frames after it.
std::atomic<std::uint32_t> published{}, lastDrawn{}, lastExtras{};
std::atomic<ImU32> stockInk{};

std::optional<ImVec2> Stage(const WorldPoint& point, float margin = 0.0F)
{
    const auto pixel = fo4hud::Project(point.x, point.y, point.z, margin);
    return pixel ? std::optional{fo4hud::ScreenToStage(*pixel)} : std::nullopt;
}

// FO4 inks warnings (rads, enemies, hostile aim) in HUDMenuUtils::GetHUDWarningColor: iHUDColorWarningR/G/B:Interface,
// 238 86 55 unless the player's INI changes it.
ImU32 WarningColor()
{
    // Asked every frame; the settings are found once, as the engine never drops one.
    static const std::array<RE::Setting*, 3> settings{RE::GetINISetting("iHUDColorWarningR:Interface"), RE::GetINISetting("iHUDColorWarningG:Interface"),
                                                      RE::GetINISetting("iHUDColorWarningB:Interface")};
    const auto channel = [](const RE::Setting* setting, int fallback) {
        return static_cast<ImU32>(std::clamp(setting ? static_cast<int>(setting->GetInt()) : fallback, 0, 255));
    };
    return IM_COL32(channel(settings[0], 238), channel(settings[1], 86), channel(settings[2], 55), 255);
}

bool Recent(const std::atomic<std::uint32_t>& stamp) { return hudrules::RecentlyDrawn(stamp.load(), published.load()); }

std::mutex vaultBoyMutex;
VaultBoyBox vaultBoyBox;
std::atomic<std::uint32_t> lastVaultBoy{};

void PublishVaultBoyBox()
{
    const auto box = fo4hud::layout::Box(fo4hud::LayoutId::VaultBoy);
    if (box.Empty()) return;
    const auto family = fo4hud::layout::CurrentFamily();
    const bool shown = fo4hud::layout::Saved(family)[fo4hud::LayoutId::VaultBoy].visible;
    const auto& display = ImGui::GetIO().DisplaySize;
    std::scoped_lock lock(vaultBoyMutex);
    vaultBoyBox = {{box.x0, box.y0, box.x1, box.y1}, display.x, display.y, shown};
    lastVaultBoy = published.load();
}

std::mutex levelUpMutex;
VaultBoyBox levelUpBox;
std::atomic<std::uint32_t> lastLevelUp{};

void PublishLevelUpMovieBox()
{
    const auto box = hud::LevelUpMovieBox();
    if (!box) return;
    const auto& display = ImGui::GetIO().DisplaySize;
    std::scoped_lock lock(levelUpMutex);
    levelUpBox = {*box, display.x, display.y, true};
    lastLevelUp = published.load();
}

std::mutex rewardModelMutex;
std::optional<VaultBoyBox> rewardModelBox;
std::atomic<std::uint32_t> lastRewardModel{};

void PublishRewardModelBox()
{
    const auto box = hud::RewardModelBox();
    const bool shown = fo4hud::layout::Saved(fo4hud::layout::CurrentFamily())[fo4hud::LayoutId::Notifications].visible;
    const auto& display = ImGui::GetIO().DisplaySize;
    std::scoped_lock lock(rewardModelMutex);
    rewardModelBox = box && shown ? std::optional{VaultBoyBox{*box, display.x, display.y}} : std::nullopt;
    lastRewardModel = published.load();
}

// Every style plays the challenge-complete sounds on the clip's frames, with the converted SeventySix.esm's own
// descriptors when it is loaded.
// A younger age than the last one drawn is the next flyout. Draw runs on the render thread, so sounds go through the
// game's task queue.
void ChallengeSounds(const hud::ChallengeDone& done)
{
    static float last = -1.0F;
    using fusionui::fo76::hud::challenge::Cue;
    fusionui::fo76::hud::challenge::Cues(done.age < last ? -1.0F : last, done.age, !done.rewardValue.empty(), [](const Cue& cue) {
        if (const auto* tasks = F4SE::GetTaskInterface())
            tasks->AddTask([cue = &cue] {
                auto* data = RE::TESDataHandler::GetSingleton();
                const bool fo76 = data && data->LookupForm<RE::BGSSoundDescriptorForm>(cue->fo76Id, "SeventySix.esm");
                RE::UIUtils::PlayMenuSound(fo76 ? cue->fo76 : cue->fo4);
            });
    });
    last = done.age;
}

class Overlay final : public fusionhud::Client {
public:
    void OnContextCreated(const fusionui::FrameContext& context) override
    {
        fusionui::fo4::InitContext();
        fusionui::icons::Load(context.d3d);
    }

    void OnDeviceLost() override { ReleasePortraits(); }

    void Draw(const fusionui::FrameContext& context) override
    {
        std::shared_ptr<PresentedFrame> frame;
        std::shared_ptr<const Extras> extras;
        {
            std::scoped_lock lock(frameMutex);
            frame = latest;
            extras = latestExtras;
        }
        const bool menuMessages = extras && extras->messagesOnly && statushud::NoticesOverMenu() &&
                                  !fusionui::fo4::menurefs::IsOpen("LoadingMenu");
        // FusionUI's HUD gate counts VATSMenu as hiding the HUD, but FO4 keeps HUDMenu up in VATS (Paint builds a frame only
        // in its VATS HUD mode); without this the leases lapsed and FO4's own meters drew there in every style.
        const auto* ui = RE::UI::GetSingleton();
        const bool menus = ui && ui->GetRuntimeData().menuSystemVisible;
        const bool vats = menus && fusionui::fo4::menurefs::IsOpen("VATSMenu");
        // The gate counts FavoritesMenu too, but FO4's own keeps its meters up and both keep the notices (Paint builds only
        // what FO4 would show).
        const bool favorites = menus && fusionui::fo4::menurefs::IsOpen("FavoritesMenu");
        // Looking away from a conversation brings the HUD back with DialogueMenu still open.
        const bool lookingAway = menus && extras && !extras->messagesOnly && fusionui::fo4::menurefs::IsOpen("DialogueMenu") &&
                                 statushud::NoticesOverMenu() && !fusionui::fo4::menurefs::IsOpen("LoadingMenu");
        hud::Palette palette;
        palette.hud = fusionui::fo76::theme::Hud(fusionui::fo76::theme::Ink);  // HUD-colour elements in the scheme's cream
        if (style::Fo4()) palette.hostile = WarningColor();
        palette = hud::Recolored(palette, fusionui::colorblind::Current());
        // Other mods' elements draw in our style and colour even while nothing of ours is up.
        fusionui::core::hudelements::SetLook(fo4hud::layout::CurrentFamily(), palette.hud);
        if ((!frame && !extras) || !(menuMessages || vats || favorites || lookingAway || fo4hud::Visible()) || hudlayoutmenu::Editing()) return;
        fusionui::icons::Load(context.d3d);
        const bool gameColor = !fusionui::uicolors::Picked(fusionui::uicolors::Role::Main) &&
                               (palette.hud & ~IM_COL32_A_MASK) == (fusionui::common::HudColor() & ~IM_COL32_A_MASK);
        stockInk = gameColor ? 0 : palette.hud | IM_COL32_A_MASK;
        fusionui::DrawsHud();
        fo4hud::Begin("##fusion-hud", fusionui::fo4::kFo76Stage);
        {
            const fusionui::styles::fo4::GlassShadow glass(statushud::ShadowOpacity());
            if (extras && extras->clock) hud::ClockWidget(*extras->clock, extras->clockHidden ? 0 : extras->alpha);
            if (extras && extras->carryWeight) hud::CarryWeightWidget(*extras->carryWeight, palette, extras->alpha * extras->carryWeightAlpha);
            if (extras && extras->deathTracker) hud::DeathTrackerWidget(*extras->deathTracker, extras->alpha);
            if (frame) {
                if (frame->model.enemy) {
                    const auto& point = frame->enemyWorld;
                    frame->model.enemy->screenPosition = point ? fo4hud::Project(point->x, point->y, point->z, ImVec2{1, 1}) : std::nullopt;
                }
                hud::Draw(frame->model, palette);
                mwb::DrawCheck(palette.hud);
                lastDrawn = published.load();
            }
            if (extras) {
                DrawExtras(*extras, palette, context);
                lastExtras = published.load();
            }
        }
        PublishLevelUpMovieBox();
        PublishRewardModelBox();
        fo4hud::End();
    }

private:
    struct Portrait {
        std::uint64_t revision{};
        fusionui::Texture texture;
    };

    void DrawExtras(const Extras& extras, const hud::Palette& palette, const fusionui::FrameContext& context)
    {
        const float alpha = extras.alpha;
        if (!extras.messagesOnly) hud::EdgeHitFlash(extras.edgeFlash, palette, alpha);
        // ScreenToStage reads the current anchor; the world pieces draw left-anchored.
        fo4hud::Anchor(fo4hud::Edge::Left);
        std::vector<hud::DamageNumber> numbers;
        const ImU32 red = statushud::RedDamageNumbers() ? fusionui::uicolors::Color(fusionui::uicolors::Role::Enemy, fusionui::colorblind::Recolor(fusionui::colorblind::Role::Hostile, WarningColor())) : 0;
        const float scale = statushud::DamageNumberScale();
        const bool bounce = statushud::BounceDamageNumbers();
        for (const auto& number : damage::Numbers()) {
            const auto at = Stage({number.world.x, number.world.y, number.world.z});
            if (!at) continue;
            hud::DamageNumber drawn{*at, number.value, number.bonus, number.resisted, number.age, red, scale};
            if (bounce) {
                const auto pose = fusionui::core::hud::DamageNumberBounce(number.age, number.id);
                if (pose.alpha <= 0) continue;
                drawn.at.x += pose.dx;
                drawn.at.y += pose.dy;
                drawn.fade = pose.alpha;
            }
            numbers.push_back(drawn);
        }
        hud::DamageNumbers(numbers, alpha);
        if (extras.damageOnly) return;
        // Over the Pip-Boy or dialogue only HUDMenu's notification group stays up; the world pieces would draw over the menu.
        if (!extras.messagesOnly) DrawWorld(extras, palette, alpha, context);
        // A crosshair here took FO4's (workshop mode keeps its dot up), so it is drawn even with the world pieces off.
        else if (extras.crosshair && extras.crosshairAlpha > 0) hud::CrosshairGroup(*extras.crosshair, palette, alpha * extras.crosshairAlpha);
        DrawNotices(extras, palette, alpha);
    }

    void DrawWorld(const Extras& extras, const hud::Palette& palette, float alpha, const fusionui::FrameContext& context)
    {
        if (extras.compassLabels) fusionui::styles::fo4::CompassLabels(*extras.compassLabels, palette, alpha);
        if (extras.nameplates) {
            std::vector<hud::Nameplate> plates;
            for (auto& plate : nameplates::Plates()) {
                auto at = Stage(plate.head);
                if (!at) {
                    const auto base = Stage(plate.base);
                    if (!base) continue;
                    at = ImVec2{base->x, 70.0F};
                }
                plate.look.at = *at;
                plates.push_back(std::move(plate.look));
            }
            hud::Nameplates(plates, palette, alpha);
        }
        std::vector<hud::WorldMarker> markers;
        using Id = fo4hud::LayoutId;
        static_assert(std::to_underlying(Id::WorldRecon) - std::to_underlying(Id::WorldQuest) + 1 == hudrules::kWorldMarkerSettings.size());
        const auto layout = fo4hud::layout::Saved(fo4hud::layout::CurrentFamily());
        for (const auto& marker : extras.markers)
            if (const auto at = Stage(marker.world);
                at && layout[static_cast<Id>(std::to_underlying(Id::WorldQuest) + hudrules::WorldMarkerGroup(marker.look.type))].visible) {
                markers.push_back(marker.look);
                markers.back().at = *at;
            }
        hud::WorldMarkers(markers, palette, alpha);
        if (extras.crosshair && extras.crosshairAlpha > 0) hud::CrosshairGroup(*extras.crosshair, palette, alpha * extras.crosshairAlpha);
        if (!extras.explosives.empty()) hud::ExplosiveWarnings(extras.explosives, palette, alpha);
        if (extras.dpad) hud::DpadPopupGroup(*extras.dpad, palette, alpha);
        if (extras.team) DrawTeam(palette, alpha, context);
        if (extras.quickLoot) hud::QuickLootPanel(*extras.quickLoot, palette, alpha);
        else if (extras.itemHover) hud::ItemHoverDetails(*extras.itemHover, palette, alpha);
    }

    void DrawNotices(const Extras& extras, const hud::Palette& palette, float alpha)
    {
        if (extras.currency) hud::CurrencyFlyout(*extras.currency, alpha);
        if (extras.challengeDone) {
            ChallengeSounds(*extras.challengeDone);
            hud::ChallengeComplete(*extras.challengeDone, alpha);
        }
        else if (extras.challenge) hud::ChallengeUpdate(*extras.challenge, alpha);
        // FO4 shows its perk-chart tutorial with a level-up: it rides the level-up notice instead of its own popup.
        const bool tutorialOnLevelUp = extras.xp && extras.xp->levelUp && extras.tutorial;
        if (tutorialOnLevelUp) {
            auto xp = *extras.xp;
            xp.hint = extras.tutorial->text;
            hud::ExperienceMeter(xp, palette, alpha);
        } else if (extras.xp) hud::ExperienceMeter(*extras.xp, palette, alpha);
        if (extras.vaultBoy) {
            hud::VaultBoyFrame({.playing = extras.vaultBoyPlaying}, palette, alpha);
            PublishVaultBoyBox();
        }
        // FO4 shows a tutorial in the messages' box; here it stacks above them.
        if (extras.tutorial && !tutorialOnLevelUp) hud::TutorialPopup(*extras.tutorial, palette, alpha);
        if (extras.messages) {
            auto list = *extras.messages;
            // Fusion HUD's build menu draws after this overlay, over the messages' slot; it shows them in its own box.
            if (workshop::MenuShown()) list.messages.clear();
            if (!list.messages.empty() || !list.objectives.empty()) hud::MessageList(list, palette, alpha);
        }
        if (extras.location) hud::LocationText(*extras.location, palette, alpha);
        if (extras.subtitle) hud::SubtitleText(*extras.subtitle, palette, alpha);
        if (extras.reward) hud::RewardBanner(*extras.reward, palette, alpha);
        if (extras.revive) hud::RevivePrompt(*extras.revive, alpha);
        if (extras.prompts) hud::PromptPanelOverlay(*extras.prompts, palette, alpha);
        if (extras.fatigue) hud::FatigueGain(*extras.fatigue, palette, alpha);
        if (extras.flashlight) hud::FlashlightIndicator(*extras.flashlight, palette, alpha);
        if (extras.powerArmorWarning) hud::PowerArmorWarningPlate(*extras.powerArmorWarning, palette, alpha);
        if (extras.vats) {
            // VatsLabels draws centre-anchored, so project under the same anchor.
            fo4hud::Anchor(fo4hud::Edge::Center);
            auto vats = *extras.vats;
            for (std::size_t i = 0; i < vats.parts.size() && i < extras.vatsPoints.size(); ++i) {
                const auto at = Stage(extras.vatsPoints[i]);
                vats.parts[i].visible = at.has_value();
                if (at) vats.parts[i].at = *at;
            }
            hud::VatsLabels(vats, palette, alpha);
        }
        if (extras.reputation) hud::ReputationMeter(*extras.reputation, palette, alpha);
        if (extras.radio) hud::RadioFlyoutPanel(*extras.radio, palette, alpha);
        if (extras.casino) hud::CasinoWidget(*extras.casino, palette, alpha);
        if (extras.fanfare) hud::CasinoFanfareBurst(*extras.fanfare, palette, alpha);
    }

    void DrawTeam(const hud::Palette& palette, float alpha, const fusionui::FrameContext& context)
    {
        std::vector<hud::TeamMember> team;
        std::map<std::uint32_t, Portrait> kept;
        auto row = [&](const pull::TeamRow& value) {
            auto member = value.member;
            if (value.rgba && value.side && context.d3d) {
                auto& portrait = portraits_[value.id];
                if (!portrait.texture || portrait.revision != value.revision) {
                    portrait.texture.Release();
                    if (auto texture = fusionui::CreateRgbaTexture(context.d3d, value.side, value.side, value.rgba)) portrait.texture = *texture;
                    portrait.revision = value.revision;
                }
                member.portrait = portrait.texture.Id();
                kept[value.id] = std::move(portrait);
                portraits_.erase(value.id);
            }
            team.push_back(std::move(member));
        };
        std::vector<std::uint32_t> ids;
        auto listed = [&](const pull::TeamRow& value) {
            ids.push_back(value.id);
            row(value);
        };
        const auto shape = pull::Team(listed);
        ReleasePortraits();
        portraits_ = std::move(kept);
        const bool weapons = shape && shape->weapon;
        statushud::TeamWeaponsWanted(weapons ? std::span<const std::uint32_t>{ids} : std::span<const std::uint32_t>{});
        if (team.empty()) return;
        if (weapons)
            for (std::size_t i = 0; i < team.size(); ++i) team[i].weapon = statushud::TeamWeapon(ids[i]);
        hud::TeamLook look;
        if (shape) {
            look.portrait = shape->portrait;
            look.shape = shape->shape == 2 ? hud::TeamLook::Shape::Circle : shape->shape == 1 ? hud::TeamLook::Shape::Rounded
                                                                                               : hud::TeamLook::Shape::Square;
            look.border = shape->border;
            look.shadow = shape->shadow;
            look.compact = shape->compact;
            look.weapon = shape->weapon;
            look.backgroundOpacity = shape->backgroundOpacity;
            look.softBorder = shape->softBorder;
            look.tint = shape->tint;
            const auto hudTile = [&](int a) { return (palette.hud & ~IM_COL32_A_MASK) | (static_cast<ImU32>(a) << IM_COL32_A_SHIFT); };
            switch (shape->background) {
            case 1: look.background = IM_COL32(128, 128, 128, 90); break;
            case 2: look.background = hudTile(90); break;
            case 3: look.background = IM_COL32(72, 76, 78, 255); break;
            case 4: look.background = hudTile(255); break;
            default: look.background = 0; break;
            }
        }
        hud::TeamRows(team, palette, alpha, look);
    }

    void ReleasePortraits()
    {
        for (auto& [id, portrait] : portraits_) portrait.texture.Release();
        portraits_.clear();
    }

    std::map<std::uint32_t, Portrait> portraits_;
};
Overlay overlay;
}

void Register() { fusionui::Register(overlay, {.name = "FusionHUD", .modal = false}); }

void Publish(std::optional<hud::Frame> frame, std::optional<Extras> extras, std::optional<WorldPoint> enemyWorld)
{
    auto next = frame ? std::make_shared<PresentedFrame>(PresentedFrame{std::move(*frame), enemyWorld}) : nullptr;
    auto nextExtras = extras ? std::make_shared<const Extras>(std::move(*extras)) : nullptr;
    const bool shown = next || nextExtras;
    const bool fading = fusionui::fo4::menurefs::IsOpen("FaderMenu");
    const auto stamp = ++published;
    {
        std::scoped_lock lock(frameMutex);
        if (hudrules::DrawnOnPublish(next != nullptr, latest != nullptr, fading)) lastDrawn = stamp;
        if (hudrules::DrawnOnPublish(nextExtras != nullptr, latestExtras != nullptr, fading)) lastExtras = stamp;
        latest = std::move(next);
        latestExtras = std::move(nextExtras);
    }
    if (shown && !fusionui::IsOpen(overlay)) fusionui::Open(overlay);
}

std::vector<hud::HudMessage> Messages()
{
    std::scoped_lock lock(frameMutex);
    return latestExtras && latestExtras->messages ? latestExtras->messages->messages : std::vector<hud::HudMessage>{};
}

bool Drawing() { return Recent(lastDrawn); }
bool ExtrasDrawing() { return Recent(lastExtras); }
ImU32 StockInk() { return stockInk.load(); }

std::optional<VaultBoyBox> VaultBoySlot()
{
    if (!Recent(lastVaultBoy)) return std::nullopt;
    std::scoped_lock lock(vaultBoyMutex);
    return vaultBoyBox;
}

std::optional<VaultBoyBox> LevelUpMovieSlot()
{
    if (!Recent(lastLevelUp)) return std::nullopt;
    std::scoped_lock lock(levelUpMutex);
    return levelUpBox;
}

std::optional<VaultBoyBox> RewardModelSlot()
{
    if (!Recent(lastRewardModel)) return std::nullopt;
    std::scoped_lock lock(rewardModelMutex);
    return rewardModelBox;
}
}
