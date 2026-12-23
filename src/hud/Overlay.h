#pragma once
#include "fusionhud/HudExtras.h"
#include "fusionhud/HudOverlays.h"

#include <array>
#include <memory>
#include <optional>
#include <vector>

namespace fusionhud::overlay {
namespace hud = fusionui::screens::hud;

struct WorldPoint {
    float x{}, y{}, z{};
};

struct WorldMarker {
    WorldPoint world;
    hud::WorldMarker look;
};

struct Extras {
    float alpha = 1.0F;
    std::shared_ptr<const hud::Clock> clock;
    std::optional<hud::CarryWeight> carryWeight;
    float carryWeightAlpha = 1.0F;  // the Contextual HUD's
    std::optional<hud::DeathTracker> deathTracker;
    bool clockHidden{};  // V.A.T.S.: it keeps its room, so the tracker under it does not jump
    bool damageOnly{};  // a scope hid the HUD: only the damage numbers stay
    bool messagesOnly{};  // the Pip-Boy or dialogue hid the HUD: FO4 keeps its notification group over it
    bool nameplates{};
    bool team{};
    std::optional<hud::Crosshair> crosshair;
    float crosshairAlpha = 1.0F;  // the Contextual HUD's
    std::vector<hud::ExplosiveWarning> explosives;
    std::vector<WorldMarker> markers;
    std::optional<hud::QuickLoot> quickLoot;
    std::optional<hud::ItemHover> itemHover;
    std::optional<hud::Reward> reward;
    std::optional<hud::CurrencyUpdate> currency;
    std::optional<hud::ChallengeProgress> challenge;
    std::optional<hud::ChallengeDone> challengeDone;
    std::optional<hud::Revive> revive;
    std::optional<hud::PromptPanel> prompts;
    std::optional<hud::Messages> messages;
    std::optional<hud::LocationName> location;
    std::optional<hud::Subtitle> subtitle;
    std::optional<hud::Experience> xp;          // an XP gain, when the native frame (which draws it otherwise) is off
    bool vaultBoy{}, vaultBoyPlaying{};
    std::optional<hud::FatigueWarning> fatigue;
    std::optional<hud::Flashlight> flashlight;
    std::optional<hud::PowerArmorWarning> powerArmorWarning;
    std::optional<hud::Tutorial> tutorial;
    std::optional<hud::ReputationUpdate> reputation;
    std::optional<hud::RadioFlyout> radio;
    std::optional<hud::CasinoResult> casino;
    std::optional<hud::CasinoFanfare> fanfare;
    std::optional<hud::VatsOverlay> vats;
    std::vector<WorldPoint> vatsPoints;
    std::optional<hud::Compass> compassLabels;
    std::array<float, 4> edgeFlash{};  // hud::EdgeHitFlash strengths; zero draws nothing
    std::optional<hud::DpadPopup> dpad;
};

// box is x0 y0 x1 y1 in pixels on a screenW x screenH display.
struct VaultBoyBox {
    std::array<float, 4> box{};
    float screenW{}, screenH{};
    bool shown = true;
};

void Register();
// Any thread.
void Publish(std::optional<hud::Frame> frame, std::optional<Extras> extras, std::optional<WorldPoint> enemyWorld = {});
// Any thread.
std::vector<hud::HudMessage> Messages();
bool Drawing();
bool ExtrasDrawing();
// The fo76 scheme's cream under that scheme, else 0. Any thread.
ImU32 StockInk();
// Any thread.
std::optional<VaultBoyBox> VaultBoySlot();
// Any thread.
std::optional<VaultBoyBox> LevelUpMovieSlot();
// hud::RewardModelBox of the last drawn frame; none without a model or with the notices hidden. Any thread.
std::optional<VaultBoyBox> RewardModelSlot();
}
