#pragma once
#include "fusionhud/HudExtras.h"

#include <optional>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace Scaleform::GFx { class Value; }

namespace fusionhud::hudcapture {
inline std::optional<float> MeterFlashOpacity(double frame)
{
    if (!std::isfinite(frame) || frame < 2 || frame > 16 || std::floor(frame) != frame) return std::nullopt;
    constexpr std::array alpha{256, 225, 195, 166, 136, 105, 77, 97, 120, 143, 166, 187, 210, 233, 256};
    return alpha[static_cast<std::size_t>(frame - 2)] / 256.0F;
}

struct Marker {
    std::string label, name;
    double x{};
    bool undiscovered{};
    double distance{-1};  // QuestAreaMarkerHooks stamps quest markers with their distance
    std::string mapSymbol;  // MarkerHooks stamps non-quest, non-enemy markers with the map's symbol (fo4_City)
    std::string locationName;
    // A location icon's height and alpha after the engine sized and faded it by distance (-1: not a location).
    double iconHeight{-1}, iconAlpha{1};
    // Advanced Compass: MarkerHooks stamps hostile markers with their actor's name and level.
    std::string actorName;
    int actorLevel{-1};
    int height{};  // MarkerIcon_mc's AbovePlayer (1) / BelowPlayer (-1) frame
    // Advanced Compass: MarkerHooks stamps the engine's RelativeMarkerHeight (1 below, 2 level, 3 above) on every marker,
    // and on quest markers the tracked objective's text and how many tracked objectives share the target.
    int relativeHeight{};
    std::string questText;
    int questCount{};
    bool mainQuest{};
    bool pet{};
};

struct Capture {
    std::optional<float> hpFlashOpacity, radsFlashOpacity, apFlashOpacity, critFlashOpacity;
    // Each widget's own fade (HUDComponentBase steps the clip's alpha) times its group's, in Fades' order.
    struct Fades {
        float hp{1}, rads{1}, ap{1}, ammo{1}, explosives{1}, effects{1}, enemy{1}, stealth{1}, crit{1}, rollover{1};
    } fades;
    std::vector<int> effectFrames;
    std::uint64_t redEffects{};  // a bit per effect frame FO4 draws red
    std::vector<Marker> markers;
    double compassRadius{};  // (CompassBar_mc.width - 2) / 2 without other mods' clips in it, the x the engine pins quest markers at; 0 if unread
    bool enemyShown{}, enemySkull{}, enemyLegendary{};
    float enemyPercent{}, enemyPreview{-1};
    std::string enemyName;
    bool stealthShown{};
    std::string stealthText;
    float stealthSpread{1};   // the meter's eased bracket gap / 70 (0..1)
    bool critShown{};
    float critFill{};
    std::vector<int> critStars;
    std::vector<float> apCosts;  // ActionPointMeter_mc's VATS segments, each a fraction of full AP
    float heat{-1};
    bool radsShown{};
    std::string radsText, ammoClip, ammoReserve;
    std::string rolloverName, holdKey, holdAction, secondKey, secondAction;
    bool rolloverUp{};  // hudrules::PromptUp
    std::uint32_t holdPad = 0xFFFFFFFFu, secondPad = 0xFFFFFFFFu;
};

struct Hint {
    std::string key, label;
    std::uint32_t pad = 0xFFFFFFFFu;  // FUSIONUI_PAD_* (hintbar::Pad), 0xFFFFFFFF none
};

struct FloatingMarker {
    std::string name, text;
    float x{}, y{}, z{};  // world point QuestAreaMarkerHooks stamps on the clip
    float alpha{1};
    double distance{-1};
    bool actor{}, hostile{};
};

struct Explosive {
    double rotation{};
    bool mine{}, car{};
};

struct LootRow {
    std::string text;
    std::vector<fusionui::screens::hud::HoverComponent> components;
    int count{1};
    bool selected{};
    // QuickContainerItemData flags (FO4's names).
    bool favorite{}, legendary{}, tagged{}, better{}, quest{}, setItem{};
    float condition{-1};
    float conditionThreshold{};
    std::string iconKey;
    double weight{-1}, value{-1};
    int glyph{-1};  // iconclass::Glyph (B21IconType); < 0 none
    bool locked{};
    float damage{-1}, armor{-1};
    std::string ammo;
    int ammoCount{-1};
    std::string favoriteKey;
    std::uint32_t radBadge{};
    std::vector<std::pair<std::string, std::string>> cardRows;  // label, value
};

struct QuickLoot {
    std::string title;
    std::vector<LootRow> rows;
    std::vector<Hint> hints;
    bool bracketed{true};
    bool chilled{};  // a food mod's fridge icon beside the name
};

// HUDMenu's centre and world-marker clips the extras replace. A part whose stock clips are missing or renamed
// (another HUD mod) is left empty, logged once, and its stock clip stays.
struct Extras {
    std::optional<std::string> crosshairState;  // StatusHUDCrosshair's B21RequestedState while the crosshair shows
    double crosshairRadius{}, crosshairScale{1};
    std::optional<std::vector<Explosive>> explosives;
    std::optional<std::vector<FloatingMarker>> floating;
    std::optional<QuickLoot> quickLoot;
    // The rollover (activate prompt) while it shows; whether an item is under the crosshair is hoveritem::Read's.
    bool hoverShown{}, hoverUp{}, hoverTagged{};  // hoverUp: hudrules::PromptUp
    float hoverCondition{-1};  // a condition mod's own bar in it
    std::string hoverName;
    std::optional<Hint> hoverHint, hoverSecondHint;
};

// HUDNotificationsGroup_mc's rows (Messages_mc, ObjectiveUpdates_mc, QuestUpdates_mc), LeftMeters_mc's LocationText_mc
// and the subtitles. Alphas are the stock fades down from the group (or LeftMeters_mc); hidden rows are left out, top
// to bottom. A `*Found` false means that clip is missing or renamed (another HUD mod), so it stays stock.
struct Notices {
    struct Message {
        std::string text;
        bool radio{};
        float alpha{1};
    };
    struct Objective {
        std::string text;
        bool completed{};
        float alpha{1};
    };
    bool messagesFound{}, objectivesFound{}, questFound{}, locationFound{};
    float groupAlpha{};  // the notification group's own fade
    std::vector<Message> messages;
    std::vector<Objective> objectives;
    std::string questType, questTitle;
    bool questShown{};
    float questAlpha{};  // QuestUpdates_mc and the notification group, FO4's own fade
    std::string location;
    float locationAlpha{};
    // BottomCenterGroup_mc.SubtitleText_mc; the speaker is empty while its field is hidden.
    bool subtitlesFound{};
    std::string subtitleSpeaker, subtitleText;
    float subtitleAlpha{};
};
Notices ReadNotices(Scaleform::GFx::Value& root);

// HUDMenu's smaller HUDComponentBase widgets: each one's fade (its own alpha times its group's; 0 while hidden) and
// what it shows. A `*Found` false means that clip is missing or renamed, so it stays stock. PromptMessageHolder_mc is
// left out: no HUD object drives it (HUDMenu::HUDMenu never adds one), so the engine never shows it.
struct Widgets {
    bool fatigueFound{}, flashlightFound{}, tutorialFound{}, powerArmorFound{};
    float fatigue{}, flashlight{}, powerArmor{};
    std::string powerArmorText;  // PowerArmorLowBatteryWarning_mc.WarningTextHolder_mc's field
};
Widgets ReadWidgets(Scaleform::GFx::Value& root);

struct Found {
    std::optional<std::vector<Scaleform::GFx::Value>> compassBar;
    std::vector<Scaleform::GFx::Value> floating;  // FloatingQuestMarkerBase's B21 markers, shown or not
    int floatingShown{}, floatingLeased{};
    std::string floatingUnleased;
};

// `root` is HUDMenu's root; `powerArmorCompass` is PowerArmorHUDMenu's CompassWidget_mc while the player is in
// power armor (HUDMenu's own compass is hidden then). nullopt when a stock clip the HUD needs is missing.
// `engineCompassRadius` is HUDMenu's HUDCompassBase radius, 0 if unread.
std::optional<Capture> Read(Scaleform::GFx::Value& root, Scaleform::GFx::Value* powerArmorCompass, bool hold, Found& found,
                            double engineCompassRadius = 0);
// hudrules::LeaseAround on a stock clip; a child from another movie than the clip's is foreign.
bool StockParts(Scaleform::GFx::Value& clip, int levels, std::vector<Scaleform::GFx::Value>& out);
// The children of HUDCrosshair_mc's colour-quad clips (CrosshairClips_mc and the four ticks), not the clips: FO4
// composites the HUD only inside those quads, and HUDFramework hosts its widgets under the crosshair and stretches the
// quads over them. A clip another mod made inside CrosshairClips_mc (AAF puts its whole window there) is left alone.
// False when a clip is missing, or when neither HUDFramework (`hosting`) nor such a clip is there to spare.
bool CrosshairArt(Scaleform::GFx::Value& crosshair, bool hosting, std::vector<Scaleform::GFx::Value>& out);
Extras ReadExtras(Scaleform::GFx::Value& root, Found& found);
}
