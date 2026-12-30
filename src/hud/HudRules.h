#pragma once
#include "core/ContextualHud.h"
#include "hud/NameplateRules.h"
#include "hud/QuestTrackerRules.h"
#include "hud/UiText.h"
#include "fusionhud/Hud.h"
#include "fusionhud/HudExtras.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fusionhud::hudrules {
namespace hud = fusionui::screens::hud;

// FO4's compass holders share one scale; a marker at the band's end sits at x = ±252. The engine's own radius is
// (CompassBar_mc.width - 2) / 2 (HUDCompassBase's constructor), which the capture reads when it can.
inline constexpr double kCompassHalfWidth = 252;
inline bool ShowLocationNames(bool advancedCompass, bool locationNames, bool healthStatus)
{
    return advancedCompass && locationNames && healthStatus;
}
// fCompMarkerHeight's default: the height FO4 sizes location icons from (HUDMarkerData::CalculateLocationMarkerScale).
inline constexpr double kCompassMarkerHeight = 30;
// The captured icon height is the engine's final size, so the share of fCompMarkerHeight is iconHeight / height.
inline float LocationMarkerScale(double iconHeight, double height = kCompassMarkerHeight)
{
    return height > 0 ? static_cast<float>(std::clamp(iconHeight / height, 0.2, 1.0)) : 1.0F;
}
// Each style's compass enemy marker and the icon size its other markers' art draws at, in that style's units.
enum class CompassStyle { kFo4, kFo76, kPipBoy3000, kSkyrim, kStarfield };
struct CompassMarkerSizes {
    float enemy, icon;
};
inline constexpr CompassMarkerSizes CompassSizes(CompassStyle style)
{
    switch (style) {
    case CompassStyle::kFo76: return {12, 50};        // the enemy dot (radius 6); quest and power armor art
    case CompassStyle::kPipBoy3000: return {10, 15};  // the actor tick; the objective pin
    case CompassStyle::kSkyrim: return {8.6F, 33.6F};
    case CompassStyle::kStarfield: return {10, 15};   // the enemy dot; mission art
    default: return {6, 30};                          // fo4: the enemy box; a location icon
    }
}
// A corpse marker is never larger than the style's enemy marker: the share of the icon size it draws at, the enemy's
// size taken the way a location's captured height is.
inline float CorpseMarkerScale(CompassStyle style)
{
    const auto sizes = CompassSizes(style);
    return LocationMarkerScale(sizes.enemy, sizes.icon);
}
inline constexpr std::size_t kMaxEffects = 8;
inline constexpr float kExperienceSeconds = 2.8F;
inline constexpr float kLevelUpSeconds = 3.0F;

// The radius FO4 placed the markers with (HUDCompassBase reads the bar's width once, when the HUD is built) wins over
// the bar's width now: a HUD replacer that resizes the bar later (FallUI HUD) would squeeze the markers to the middle.
inline double CompassRadius(double engineRadius, double barRadius)
{
    return std::isfinite(engineRadius) && engineRadius > 0 ? engineRadius : barRadius;
}

inline float CompassPosition(double x, double radius = kCompassHalfWidth, double rightEnd = 1)
{
    return std::isfinite(x) ? static_cast<float>(std::clamp(x / radius, -1.0, rightEnd)) : 0.0F;
}

enum class DistanceUnits { kMetric, kImperial, kGeneric };
inline DistanceUnits DistanceUnitsMode(std::string_view value)
{
    return value == "imperial" ? DistanceUnits::kImperial : value == "generic" ? DistanceUnits::kGeneric : DistanceUnits::kMetric;
}

// Game units to whole metres ("120m"), or with `km` tenths of a kilometre from 1 km ("2.0km"). Imperial reads whole
// feet ("350ft"), with `km` tenths of a mile from 0.1 mi ("1.2mi"); generic the bare game units ("24500"). A negative
// or unknown distance has no label.
inline std::string DistanceLabel(double units, bool km = false, DistanceUnits system = DistanceUnits::kMetric)
{
    if (!std::isfinite(units) || units < 0) return {};
    if (system == DistanceUnits::kGeneric) return std::to_string(std::lround(units));
    if (system == DistanceUnits::kImperial) {
        const long feet = std::lround(units * 0.0142875 / 0.3048);
        if (!km || feet < 528) return std::to_string(feet) + "ft";
        const long tenths = std::lround(static_cast<double>(feet) / 528);
        return std::to_string(tenths / 10) + "." + std::to_string(tenths % 10) + "mi";
    }
    const long metres = std::lround(units * 0.0142875);
    if (km && metres >= 1000) return std::to_string(metres / 1000) + "." + std::to_string(metres % 1000 / 100) + "km";
    return std::to_string(metres) + "m";
}

/// Hunger and thirst bars exist only in Survival or when a needs mod (Tales) reports values.
inline constexpr bool NeedsActive(bool survival, bool providerNeeds) { return survival || providerNeeds; }

// Empty and full can be either way round, so a count of hunger stages reads as well as a 0..100 meter; < 0 when it
// can't be read.
inline float NeedFill(float value, float empty, float full)
{
    return std::isfinite(value) && std::isfinite(empty) && std::isfinite(full) && full != empty
               ? std::clamp((value - empty) / (full - empty), 0.0F, 1.0F)
               : -1.0F;
}

// A needs mod's sleep stages (0 rested .. worst) as the nearest Survival sleep level, so the sleep meter empties in
// step with staged hunger and thirst and turns red at the worst stage; < 0 when it can't be read.
inline int StagedSleepLevel(float stage, float worst)
{
    const float fill = NeedFill(stage, worst, 0);
    if (fill < 0) return -1;
    constexpr float kRested = static_cast<float>(hud::SleepLevel::Rested), kWorst = static_cast<float>(hud::SleepLevel::Incapacitated);
    return static_cast<int>(std::lround(kWorst - fill * (kWorst - kRested)));
}

// Advanced Needs 76 keeps the game day each hygiene chore falls due: a bath 2 days after the last, teeth 1 day after
// brushing. The meter shows the time left to the sooner of the chores switched on (nullopt: off); < 0 when neither is.
inline float An76HygieneFill(float today, std::optional<float> bathDue, std::optional<float> teethDue)
{
    float fill = -1;
    for (const auto& [due, days] : {std::pair{bathDue, 2.0F}, std::pair{teethDue, 1.0F}}) {
        const float part = due ? NeedFill(*due - today, 0, days) : -1.0F;
        if (part >= 0) fill = fill < 0 ? part : std::min(fill, part);
    }
    return fill;
}

inline std::string LocationTitle(std::string_view name, bool discovered, std::size_t chars);

// The Advanced Compass title over a hostile: "Raider · Lvl 7", the name cut like a location's.
inline std::string CompassTitle(std::string_view name, int level, bool showName = true)
{
    if (name.empty()) return {};
    const auto lvl = level >= 0 ? std::vformat(fusionhud::i18n::Text("$FusionHUD_LvlN", "Lvl {}"), std::make_format_args(level)) : std::string{};
    if (!showName) return lvl;
    const auto cut = LocationTitle(name, true, 18);
    return lvl.empty() ? cut : cut + " \xC2\xB7 " + lvl;
}

// A stock compass marker clip: its frame label, instance name (the marker hooks name quest doors "B21:QuestDoor"
// and ally/neutral/corpse enemy markers "B21:Ally"/"B21:Neutral"/"B21:Corpse"), whether a Location's icon child is undiscovered and
// the distance they stamp on quest markers.
// FO4 MARKER_TYPE -> the map's symbol, as the Full Screen Map names its marker art (fo4_<stem>, or fo76_<stem> in
// the fo76 family).
inline std::string MapSymbol(unsigned type)
{
    static constexpr std::string_view kStems[]{
        "Cave", "City", "DiamondCity", "Encampment", "Industrial", "GovtBuilding", "Metro", "MilitaryBase",
        "Landmark", "Office", "RuinsTown", "RuinsUrban", "Sanctuary", "Settlement", "Sewer", "Vault",
        "Airfield", "BunkerHill", "Camper", "Car", "Church", "CountryClub", "CustomHouse", "DriveIn",
        "ElevatedHighway", "FaneuilHall", "Farm", "FillingStation", "Forest", "GoodNeighbor", "Graveyard", "Hospital",
        "IndustrialDome", "IndustrialStacks", "Institute", "IrishPride", "Junkyard", "Observatory", "Pier", "PondOrLake",
        "Quarry", "RadioactiveArea", "RadioTower", "Salem", "School", "Shipwreck", "Submarine", "SwanPond",
        "SynthHead", "Town", "BOS", "Brownstone", "Bunker", "Castle", "Skyscraper", "Libertalia",
        "Lowrise", "Minutemen", "PoliceStation", "Prydwen", "RailroadFaction", "Railroad", "Satellite", "Sentinel",
        "USSConstitution", "Mechanist", "RaiderSettlement", "VassalSettlement", "PotentialVassalSettlement", "BottlingPlant", "Galactic", "Hub",
        "KiddieKingdom", "Monorail", "Rides", "Safari", "WildWest", "POI", "Disciples", "Operators",
        "Pack", "Door", "POI", "Quest", "QuestDoor", "QuestMultiple", "PlayerSet", "PlayerLocation",
        "PowerArmor", "Dogmeat", "Teammate"};
    return "fo4_" + std::string(type < std::size(kStems) ? kStems[type] : "POI");
}

// The icon key a compass marker with map symbol `symbol` draws: the fo76_ map art in the fo76 family, then FO4's map
// art, then `fallback` when no pack has either.
template <class HasArt>
std::string MapIconKey(std::string_view symbol, bool fo76, std::string_view fallback, HasArt&& hasArt)
{
    if (!symbol.starts_with("fo4_")) return std::string(fallback);
    if (fo76) {
        const auto key = "fo76_" + std::string(symbol.substr(4));
        if (hasArt(key)) return key;
    }
    return hasArt(symbol) ? std::string(symbol) : std::string(fallback);
}

// The key is map-marker art (MapIconKey found one), not a style's own compass fallback.
inline bool IsMapIconKey(std::string_view key) { return key.starts_with("fo4_") || key.starts_with("fo76_"); }
// The power armor marker's art (PowerArmorMarker): its map icon or the compass fallback.
inline bool IsPowerArmorIconKey(std::string_view key) { return key.ends_with("_PowerArmor") || key == "compass.powerarmor"; }

// RightMeters_mc's clips the native frame replaces. None in power armor, where the game's own readout stays up.
inline std::vector<const char*> RightFrameClips(bool powerArmor)
{
    if (powerArmor) return {"HUDActiveEffectsWidget_mc"};  // the helmet's gauges stay the game's
    return {"ActionPointMeter_mc", "HUDActiveEffectsWidget_mc", "AmmoCount_mc", "ExplosiveAmmoCount_mc"};
}

// A clip HUDMenu.swf's timeline did not place: HUDFramework parents its widget container (a Sprite, which only code makes;
// timeline symbols are MovieClips) under CompassBar_mc, and in power armor its widgets (other SWFs' roots) under
// HUDCrosshair_mc. An empty url is one Scaleform did not report, so it never marks a clip.
inline bool ForeignClip(bool container, bool movieClip, std::string_view movieUrl, std::string_view hudUrl)
{
    return (container && !movieClip) || (!movieUrl.empty() && !hudUrl.empty() && movieUrl != hudUrl);
}

// The stock parts to lease for `clip`: the clip itself or, when a foreign clip sits up to `levels` below it, the stock
// parts around that one, so a lease never hides another mod's widget. True when `clip` went in whole.
template <class Node, class Children, class Foreign>
bool LeaseAround(const Node& clip, int levels, std::vector<Node>& out, Children&& children, Foreign&& foreign)
{
    std::vector<Node> parts;
    bool split = false;
    if (levels > 0)
        for (const auto& child : children(clip)) {
            if (foreign(child)) split = true;
            else if (!LeaseAround(child, levels - 1, parts, children, foreign)) split = true;
        }
    if (!split) {
        out.push_back(clip);
        return true;
    }
    out.insert(out.end(), parts.begin(), parts.end());
    return false;
}

template <class Node>
struct LeaseSet {
    std::vector<std::pair<Node, double>> held;

    template <class SetAlpha>
    void Restore(SetAlpha&& set)
    {
        for (auto& [clip, alpha] : held) set(clip, alpha);
        held.clear();
    }
    // All or none: a clip that refuses alpha 0 puts every clip back.
    template <class Alpha, class SetAlpha>
    bool Lease(const std::vector<Node>& clips, Alpha&& alpha, SetAlpha&& set)
    {
        for (const auto& clip : clips) held.emplace_back(clip, alpha(clip));
        for (auto& [clip, was] : held)
            if (was != 0 && !set(clip, 0.0)) {
                Restore(set);
                return false;
            }
        return true;
    }
};

// A location's compass art: the map's (MapIconKey) and, while undiscovered, that marker's Undiscovered outline frame.
template <class HasArt>
std::string LocationIconKey(std::string_view symbol, bool fo76, bool undiscovered, std::string_view fallback, HasArt&& hasArt)
{
    auto key = MapIconKey(symbol, fo76, fallback, hasArt);
    if (undiscovered && hasArt(key + ".outline")) key += ".outline";
    return key;
}

// `advanced` (Advanced Compass) also labels hostiles and locations, in km from 1 km. `rightEnd` is the position of the
// style's right end, past 1 in a bar that shows more than the game's view there.
inline std::optional<hud::CompassMarker> CompassMarker(std::string_view label, std::string_view name, double x,
                                                       bool undiscovered = false, double distance = -1, bool advanced = false,
                                                       double radius = kCompassHalfWidth, bool enemyLabels = true,
                                                       DistanceUnits units = DistanceUnits::kMetric, double rightEnd = 1)
{
    // HUDCompassMarkerBase::UpdateCompassMarkerDisplay pins out-of-view quest markers at x = ±radius and lets the
    // others run 15% past it (markers::ReachPastView: every marker, all the way round); those stay hidden here.
    const bool quest = label.starts_with("Quest") || label.starts_with("MainQuest") || label == "Door" || name.starts_with("B21:MainQuest");
    if (!quest && std::isfinite(x) && (x < -(radius + 1) || x > radius * rightEnd + 1)) return std::nullopt;
    hud::CompassMarker marker;
    marker.position = CompassPosition(x, radius, rightEnd);
    marker.frame = label;
    if (advanced) marker.distance = std::isfinite(distance) ? distance : -1;
    if (name == "B21:MainQuest" || label.starts_with("MainQuest")) {
        marker.icon = "compass.quest.main";
        marker.label = DistanceLabel(distance, advanced, units);
    } else if (name == "B21:QuestDoor" || label == "QuestDoor" || label == "Door") {
        // The objective is behind this door: the Full Screen Map's quest-door art (fo76mm::quest_marker::SelectIcon).
        marker.icon = "compass.quest.door";
        marker.label = DistanceLabel(distance, advanced, units);
    } else if (label == "Quest" || label.starts_with("Quest")) {
        marker.icon = "compass.quest";
        marker.label = DistanceLabel(distance, advanced, units);
    } else if (name == "B21:Corpse") {
        // CompassRelations queues lootable corpses as enemy markers; they draw their own icon, like power armor's.
        marker.icon = "compass.corpse";
        marker.frame = "Corpse";
        marker.label = DistanceLabel(distance, advanced, units);
    } else if (label == "Enemy" || label == "EnemyTargeted") {
        marker.icon = "compass.enemy";
        marker.hostile = name != "B21:Ally" && name != "B21:Neutral" && name != "B21:Team";
        if (advanced && enemyLabels && marker.hostile) marker.label = DistanceLabel(distance, true, units);
    } else if (label.empty())
        return std::nullopt;
    else {
        // Locations, and FO4 marker types with no fo76_ art, draw as the landmark on the line.
        marker.icon = undiscovered ? "compass.location.undiscovered" : "compass.location";
        marker.isLocation = true;
        marker.undiscovered = undiscovered;
        if (advanced) marker.label = DistanceLabel(distance, true, units);
    }
    return marker;
}

inline constexpr std::size_t kCompassNameChars = 18;

// A location's compass name: "???" until discovered (the Pip-Boy map's CanTravelTo flag), then the name cut to
// `chars` characters with "..." (UTF-8 safe).
inline std::string LocationTitle(std::string_view name, bool discovered, std::size_t chars = kCompassNameChars)
{
    if (!discovered) return "???";
    std::size_t end = 0, count = 0;
    while (end < name.size() && count < chars) {
        ++end;
        while (end < name.size() && (static_cast<unsigned char>(name[end]) & 0xC0) == 0x80) ++end;
        ++count;
    }
    return end < name.size() ? std::string(name.substr(0, end)) + "..." : std::string(name);
}

// A quest marker's title: the tracked objective's text, cut like a location's, and "(+N)" for the other tracked
// objectives on the same target (or behind the same door).
inline std::string QuestLabel(std::string_view text, int objectives)
{
    auto label = text.empty() ? std::string{} : LocationTitle(text, true, kCompassNameChars);
    if (objectives > 1) label += (label.empty() ? "(+" : " (+") + std::to_string(objectives - 1) + ")";
    return label;
}

enum class HeightArrows { kOff, kFocused, kAll };
inline HeightArrows HeightArrowsMode(std::string_view value)
{
    return value == "all" ? HeightArrows::kAll : value == "focused" ? HeightArrows::kFocused : HeightArrows::kOff;
}
// HUDMarkerData's RelativeMarkerHeight (1 below, 2 level, 3 above), which the engine sets for every marker type past
// fQuestMarkerZDiffThreshold either way; the arrow's sign.
inline int HeightSign(int relative) { return relative == 3 ? 1 : relative == 1 ? -1 : 0; }

// The marker the focused-only arrow goes on: the targeted enemy, else the labelled marker nearest the band's centre.
inline int CompassFocused(const std::vector<hud::CompassMarker>& markers)
{
    int best = -1;
    for (std::size_t i = 0; i < markers.size(); ++i) {
        const auto& marker = markers[i];
        if (marker.frame == "EnemyTargeted") return static_cast<int>(i);
        if (marker.label.empty() && marker.title.empty()) continue;
        if (best < 0 || std::abs(marker.position) < std::abs(markers[static_cast<std::size_t>(best)].position)) best = static_cast<int>(i);
    }
    return best;
}

// Puts `signs[i]` (HeightSign) beside each labelled marker's text as `mode` allows; that arrow replaces FO4's own one
// over the icon.
inline void ApplyHeightArrows(std::vector<hud::CompassMarker>& markers, const std::vector<int>& signs, HeightArrows mode)
{
    if (mode == HeightArrows::kOff) return;
    const int focused = mode == HeightArrows::kFocused ? CompassFocused(markers) : -1;
    for (std::size_t i = 0; i < markers.size() && i < signs.size(); ++i) {
        auto& marker = markers[i];
        const bool shown = mode == HeightArrows::kAll || static_cast<int>(i) == focused;
        if (marker.label.empty() && marker.title.empty()) {
            // Enemy, ally and neutral dots have no text and FO4 gives them no arrow: theirs goes on the icon, like quests'.
            if (shown && (marker.frame == "Enemy" || marker.frame == "EnemyTargeted")) marker.height = signs[i];
            continue;
        }
        if (shown) marker.arrow = signs[i];
        if (marker.arrow) marker.height = 0;
    }
}

// [Compass] s{Team,Follower,Neutral}Color: one of seven presets, or "custom" for `custom` (0xRRGGBB). "hud" (and anything
// unknown) is 0: the style's own ink.
inline ImU32 CompassColor(std::string_view preset, unsigned custom)
{
    const auto rgb = [](unsigned value) { return IM_COL32(value >> 16 & 0xFF, value >> 8 & 0xFF, value & 0xFF, 255); };
    if (preset == "custom") return rgb(custom);
    if (preset == "white") return rgb(0xFFFFFF);
    if (preset == "green") return rgb(0x6EE06E);
    if (preset == "cyan") return rgb(0x5EDBFF);
    if (preset == "blue") return rgb(0x5A8CFF);
    if (preset == "yellow") return rgb(0xFFE14D);
    if (preset == "purple") return rgb(0xC08CFF);
    return 0;
}

struct RelationColors {
    ImU32 team{}, ally{}, neutral{};
};
// The colour of the dot CompassRelations names "B21:Team" / "B21:Ally" / "B21:Neutral"; 0 for anything else.
inline ImU32 RelationColor(std::string_view name, const RelationColors& colors)
{
    return name == "B21:Team" ? colors.team : name == "B21:Ally" ? colors.ally : name == "B21:Neutral" ? colors.neutral : 0;
}

// The last power armor the player used: hidden while worn, and while it sits in another exterior worldspace (the
// engine's own marker path already drops frames no door reaches). A null world is an interior or unknown.
inline bool PowerArmorMarkerShown(bool worn, const void* armorWorld, const void* playerWorld)
{
    return !worn && !(armorWorld && playerWorld && armorWorld != playerWorld);
}

// The power armor marker FO4 emits (map symbol fo4_PowerArmor): its map art and always its distance.
template <class HasArt>
void PowerArmorMarker(hud::CompassMarker& marker, double distance, bool fo76, HasArt&& hasArt,
                      DistanceUnits units = DistanceUnits::kMetric)
{
    marker.icon = MapIconKey("fo4_PowerArmor", fo76, "compass.powerarmor", hasArt);
    marker.isLocation = false;
    marker.undiscovered = false;
    marker.distance = std::isfinite(distance) ? distance : -1;
    marker.label = DistanceLabel(distance, true, units);
}

// A provider's compass point (FUSIONHUD_CompassPoint) `d` game units from the player: placed by its bearing against
// `heading` (the camera's yaw, degrees clockwise from +Y, as FO4 places its own markers: the body may face elsewhere and
// the cell's north rotation only turns the letters), the band spanning kCompassHalfView each way; drawn as
// the power armor marker with its distance, in `icon`'s art when there is any (a map symbol: the style's map art), its
// `label` before the distance. None past the band's ends (`rightEnd` as in CompassMarker).
template <class HasArt>
std::optional<hud::CompassMarker> PointMarker(double dx, double dy, double dz, float heading, std::string_view icon, std::string_view label,
                                              bool fo76, HasArt&& hasArt, DistanceUnits units = DistanceUnits::kMetric, double rightEnd = 1)
{
    if (dx == 0 && dy == 0) return std::nullopt;
    const double off = std::remainder(std::atan2(dx, dy) * 180.0 / 3.14159265358979323846 - heading, 360.0);
    if (off < -hud::kCompassHalfView || off > hud::kCompassHalfView * rightEnd) return std::nullopt;
    hud::CompassMarker marker;
    PowerArmorMarker(marker, std::sqrt(dx * dx + dy * dy + dz * dz), fo76, hasArt, units);
    // An empty frame on a tracked target draws the FO4 quest pin over the provider's art.
    marker.frame = "Provider";
    if (icon.starts_with("fo4_")) marker.icon = MapIconKey(icon, fo76, marker.icon, hasArt);
    else if (!icon.empty() && hasArt(icon)) marker.icon = std::string(icon);
    marker.title = std::string(label);
    marker.position = static_cast<float>(off / hud::kCompassHalfView);
    // The same shape the game's own custom marker ("PlayerSet") gets.
    if (icon == "fo4_PlayerSet") {
        marker.frame = "PlayerSet";
        marker.isLocation = true;
        marker.icon = MapIconKey(icon, fo76, "compass.location", hasArt);
    }
    return marker;
}

// FO4's HUDActiveEffectsWidget IconFrame numbers, as the converted movie named them.
inline std::string_view StockEffectName(int frame)
{
    static constexpr std::string_view kNames[]{"AdrenalineIcon", "DiseaseIcon", "SleepIcon", "HungerIcon", "ThristIcon",
                                               "ChemsIcon", "StimpakIcon", "FoodIcon", "AlcoholIcon", "StealthBoyIcon"};
    return frame >= 49 && frame <= 58 ? kNames[frame - 49] : std::string_view{};
}

// An effect frame name ("MutationIcon") -> fusionui icon key ("effect.mutation").
inline std::string EffectKey(std::string_view frame)
{
    if (frame.ends_with("Icon")) frame.remove_suffix(4);
    std::string name;
    for (const char c : frame) name += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    // The effect data spells it "thrist".
    if (name == "thrist") name = "thirst";
    else if (name == "genericeffect") name = "generic";
    return "effect." + name;
}

struct KeywordEffect {
    std::string frame;
    bool negative{};
    float remaining{-1};  // 0..1 of the duration left, < 0 untimed
};

// Card order: stack cards (Bullet Storm, Onslaught), providers' keyword effects, then the stock FO4 categories no
// keyword covers (`replaced` names categories a keyword effect already stands for). One card per frame, eight at most.
// `stockRed` has the bit of each stock frame FO4 draws red.
inline std::vector<hud::Effect> Effects(const std::vector<int>& stacked, const std::vector<KeywordEffect>& keyworded,
                                        const std::vector<std::string>& replaced, const std::vector<int>& stockFrames,
                                        std::uint64_t stockRed = 0)
{
    std::vector<hud::Effect> cards;
    std::vector<std::string> shown;
    for (const auto stacks : stacked)
        if (stacks > 0 && cards.size() < kMaxEffects) cards.push_back({"effect.onslaught", false, stacks});
    const auto add = [&](std::string_view frame, bool negative, float remaining) {
        if (cards.size() >= kMaxEffects || frame.empty() || std::ranges::find(shown, frame) != shown.end()) return;
        shown.emplace_back(frame);
        cards.push_back({EffectKey(frame), negative, 0, remaining});
    };
    for (const auto& effect : keyworded) add(effect.frame, effect.negative, effect.remaining);
    shown.insert(shown.end(), replaced.begin(), replaced.end());
    for (const auto frame : stockFrames) add(StockEffectName(frame), frame >= 0 && frame < 64 && (stockRed >> frame & 1), -1);
    return cards;
}

inline std::string PercentText(float fraction)
{
    return std::to_string(std::isfinite(fraction) ? static_cast<int>(std::lround(100 * std::max(0.0F, fraction))) : 0);
}

// A stock counter's number ("+12", "--" reads 0).
inline int Digits(std::string_view text)
{
    int value = 0;
    for (const char c : text)
        if (c >= '0' && c <= '9' && value < 100000000) value = value * 10 + (c - '0');
    return value;
}

inline std::optional<std::pair<int, int>> Ammo(std::string_view clip, std::string_view reserve)
{
    if (clip.empty() && reserve.empty()) return std::nullopt;
    return std::pair{Digits(clip), Digits(reserve)};
}

// A gun in the left hand: its magazine and the rounds the inventory holds beyond the loaded magazines. `shared`: the right
// hand's gun takes the same rounds, so its magazine is off the reserve too.
struct LeftGun {
    int clip{}, reserve{};
    bool shared{};
};
// Adds the left gun's counter (hud::Right::leftAmmo) beside the right hand's; with no gun in the right hand it is the only
// counter. Shared rounds show the left gun's reserve for both: the stock counter's is newer than the sample, and two
// reserves that differ for a moment after a shot switch hud::AmmoLine to its longer form.
using Counter = std::optional<std::pair<int, int>>;
inline void AddLeftGun(Counter& right, Counter& left, const LeftGun& gun)
{
    if (!right) {
        right = std::pair{gun.clip, gun.reserve};
        return;
    }
    left = std::pair{gun.clip, gun.reserve};
    if (gun.shared) right->second = gun.reserve;
}
// The ammo name in the counter's order (hud::AmmoLine): the left hand's first, one name when both guns load the same rounds.
inline std::string AmmoNames(std::string_view right, std::string_view left)
{
    if (left.empty() || left == right) return std::string(right);
    return right.empty() ? std::string(left) : std::format("{} | {}", left, right);
}

// The immersion toggles ([Status] bHideAmmo, bHideGrenades, bHideNeeds): applied to the finished frame, so every style
// draws without the element and closes up around it as it does when there is nothing to show.
struct Immersion {
    bool ammo{}, grenades{}, needs{};
};
inline void HideForImmersion(hud::Right& right, const Immersion& hide)
{
    if (hide.ammo) {
        right.ammo.reset();
        right.leftAmmo.reset();
    }
    if (hide.grenades) {
        right.explosives = -1;
        right.explosiveRuns.clear();
    }
    if (hide.needs) {
        right.hunger = right.thirst = right.hygiene = -1;
        right.readouts.clear();
        right.sleep = -1;
        std::erase_if(right.effects, [](const hud::Effect& effect) {
            return effect.icon == "effect.hunger" || effect.icon == "effect.thirst" || effect.icon == "effect.sleep";
        });
    }
}

// [QuickLoot] bHideCompletely: no list, Fusion's or FO4's, while the model loots (QuickContainerMode 0) or steals (6) from
// a container; the other modes (companions, power armor, turrets, workshops) keep their prompts.
inline constexpr bool QuickLootHidden(bool hide, int mode) { return hide && (mode == 0 || mode == 6); }

// Whether FO4 still offers its activate prompt. Dropping one hides the name and the buttons at once, but the name's text
// stays in the widget while that fades, also with the crosshair already on something that has no prompt of its own.
inline bool PromptUp(std::string_view name, bool nameVisible, bool buttons)
{
    return buttons || (nameVisible && name.find_first_not_of(' ') != std::string_view::npos);
}

// Whether an offered prompt is drawn anew, or as it was last drawn. The crosshair leaves a target a moment before FO4 drops
// its prompt, but FO4 also offers prompts with nothing picked (a commanded companion's Move, at the ground): those read
// differently from the last one.
inline constexpr bool PromptLive(bool up, bool picked, bool sameText) { return up && (picked || !sameText); }

// What stays of a hidden quick loot: the container's name with the key that activates it, drawn as an item hover.
inline hud::ItemHover QuickLootPrompt(std::string_view title, std::string_view key, std::uint32_t pad = hud::kNoPad)
{
    hud::ItemHover prompt;
    prompt.name = title;
    prompt.key = key.empty() ? "E" : std::string(key);
    prompt.action = fusionhud::i18n::Text("$FusionHUD_Open", "OPEN");
    prompt.pad = pad;
    return prompt;
}

// Crit meter stars: frame 2 is a filled bank.
inline int CritBanks(const std::vector<int>& starFrames)
{
    return static_cast<int>(std::ranges::count_if(starFrames, [](int frame) { return frame >= 2; }));
}

// A legendary FO4 target the rank roller has no rank for still shows one star.
inline int EnemyStars(int rank, bool legendary) { return std::clamp(rank <= 0 && legendary ? 1 : rank, 0, 5); }

// HUDTargetHealthModel: while VATS forces the target's percent, MeterBar_mc holds that forced value and Optional_mc the
// live health; outside it Optional_mc is 0. VATS forces the health left after its predicted damage
// (VatsMenuObj::RefreshActions: (health - sum of PredictCommandDamage) / max), so it is the damage preview.
struct EnemyMeter {
    float health, preview;  // preview < 0: none
};
inline EnemyMeter EnemyHealth(float meter, float background)
{
    if (background <= 0) return {meter, -1};
    return {background, meter < background ? std::max(meter, 0.0F) : -1.0F};
}

// `details` ([Status] bQuestDetails) keeps the extras: side quests, timers, meters, labels and finished states; off,
// titles and texts only.
inline hud::Quest Quest(const questtracker::Quest& row, bool details = true)
{
    hud::Quest quest{.title = row.title, .main = row.type == questtracker::DisplayType::kMain,
                     .event = row.type == questtracker::DisplayType::kEvent};
    if (details) {
        quest.side = row.type == questtracker::DisplayType::kSide;
        quest.timer = row.timer;
    }
    for (const auto& objective : row.objectives) {
        if (!details) {
            quest.objectives.push_back({objective.title});
            continue;
        }
        const auto state = objective.state == questtracker::State::kComplete ? hud::ObjectiveState::Completed :
                           objective.state == questtracker::State::kFailed   ? hud::ObjectiveState::Failed :
                                                                               hud::ObjectiveState::Open;
        quest.objectives.push_back({.text = objective.title, .state = state, .optional = objective.optional, .orObjective = objective.orObjective,
                                    .timer = objective.timer, .progress = objective.progress, .twoWay = objective.twoWay,
                                    .left = objective.left, .right = objective.right, .alert = objective.alert});
    }
    return quest;
}

// The Daily Op row leads, then the tracker's rows (already event-first, linger-held and capped).
inline std::vector<hud::Quest> Quests(const std::optional<questtracker::Quest>& operation, const std::vector<questtracker::Quest>& rows,
                                      bool details = true)
{
    std::vector<hud::Quest> quests;
    if (operation) quests.push_back(Quest(*operation, details));
    for (const auto& row : rows) quests.push_back(Quest(row, details));
    return quests;
}

inline std::string ObjectiveLine(const hud::Objective& objective)
{
    std::string line;
    const auto add = [&](std::string_view part) { line.append(part).append(" "); };
    if (objective.state == hud::ObjectiveState::Completed) add(fusionhud::i18n::Text("$FusionHUD_QuestCompleted", "COMPLETED"));
    else if (objective.state == hud::ObjectiveState::Failed) add(fusionhud::i18n::Text("$FusionHUD_QuestFailed", "FAILED"));
    else if (objective.optional) add(fusionhud::i18n::Text("$FusionHUD_QuestOptional", "OPTIONAL"));
    if (objective.timer >= 0) add(questtracker::TimerText(objective.timer));
    if (objective.orObjective) add(fusionhud::i18n::Text("$FusionHUD_QuestOr", "OR"));
    return line + objective.text;
}

// The line under a timed quest's title (HUDQuestTrackerEntry Timer_mc).
inline std::string TimeRemaining(float seconds)
{
    const auto time = questtracker::TimerText(seconds);
    return std::vformat(fusionhud::i18n::Text("$FusionHUD_QuestTimeRemaining", "TIME REMAINING - {}"), std::make_format_args(time));
}

inline float AlertPulse(double now) { return 0.66F + 0.34F * static_cast<float>(std::cos(now * 6.283185307179586)); }

// One experience gain as a provider publishes it (FUSIONHUD_Experience).
struct ExperienceChange {
    std::uint32_t startLevel{}, endLevel{};
    float addedXP{}, percentStart{}, percentEnd{};
    std::uint32_t sequence{};
};

// Plays each XP change once; the meter leaves after `seconds` (a level-up's after `levelUpSeconds`). A rolling meter
// (FO4's, hud::RollExperience) also runs its whole roll plus FO4's hold, and reaches the level-up, the new level and
// the counted gain only as the bar gets there. Done() is the last finished sequence, which the presentation queue then
// drops.
class ExperienceTimer {
public:
    std::optional<hud::Experience> Advance(const std::optional<ExperienceChange>& change, float delta,
                                         float seconds = kExperienceSeconds, float levelUpSeconds = kLevelUpSeconds, bool rolls = false)
    {
        if (!change) return std::nullopt;
        const bool levelUp = change->endLevel > change->startLevel;
        const float to = static_cast<float>(change->endLevel - change->startLevel) + change->percentEnd;
        if (change->sequence != sequence_) {
            sequence_ = change->sequence;
            elapsed_ = 0;
            lifetime_ = levelUp ? levelUpSeconds : seconds;
            if (rolls)
                lifetime_ = std::max(lifetime_, hud::ExperienceRollSeconds(change->percentStart, to) +
                                                    (levelUp ? hud::kExperienceLevelUpHoldSeconds : hud::kExperienceHoldSeconds));
        }
        elapsed_ += std::max(0.0F, delta);
        if (elapsed_ >= lifetime_) done_ = sequence_;
        if (done_ == sequence_) return std::nullopt;
        hud::Experience xp{.level = static_cast<int>(levelUp ? change->endLevel : change->startLevel),
                           .gained = static_cast<int>(std::lround(change->addedXP)),
                           .from = change->percentStart, .to = to, .levelUp = levelUp, .age = elapsed_};
        if (rolls) {
            const auto roll = hud::RollExperience(xp.from, xp.to, elapsed_);
            xp.level = static_cast<int>(change->startLevel) + roll.levels;
            xp.gained = static_cast<int>(std::lround(change->addedXP * roll.share));
            xp.levelUp = roll.levelUp;
        }
        return xp;
    }
    std::uint32_t Done() const { return done_; }
    void Clear() { *this = {}; }

private:
    std::uint32_t sequence_{}, done_{};
    float elapsed_{};
    float lifetime_{kExperienceSeconds};
};

// The level-up Vault Boy plays once a gain, for `seconds` from the roll's first new level; then the meter shows the
// level it has rolled to (a gain over several levels rolls on ~7 s a level, which would loop the movie the whole way).
inline bool LevelUpShowing(const hud::Experience& xp, float seconds)
{
    return xp.levelUp && (xp.age < 0 || xp.age < std::max(0.0F, 1.0F - xp.from) / hud::kExperienceRollPerSecond + seconds);
}

// FO4's GamePlayFormulas::GetRequiredExperiencePoints: the total XP a level starts at, from iXPBase and iXPBumpBase.
inline float RequiredExperience(int level, int base, int bump)
{
    return static_cast<float>(bump) * 0.5F * static_cast<float>(level - 1) * static_cast<float>(level - 2) +
           static_cast<float>(base * (level - 1));
}

inline int ExperienceLevel(float xp, int base, int bump)
{
    int level = 1;
    while (level < 65535 && RequiredExperience(level + 1, base, bump) <= xp) ++level;
    return level;
}

// How far `xp` (the Experience actor value, a running total) is through `level`, 0..1.
inline float LevelFraction(float xp, int level, int base, int bump)
{
    const float start = RequiredExperience(level, base, bump), span = RequiredExperience(level + 1, base, bump) - start;
    return span > 0 ? std::clamp((xp - start) / span, 0.0F, 1.0F) : 0.0F;
}

// The game's own XP as ExperienceTimer changes: each rise of the total is one gain (a new sequence), kept until
// the next. The first reading, and any drop (a load, a console edit), only sets the baseline. The levels come from the
// total itself: the player's level can change a sample after the XP (player.modav experience), which read as a gain
// that never levelled up.
class GameExperience {
public:
    const std::optional<ExperienceChange>& Update(float xp, int base, int bump)
    {
        if (seen_ && xp > xp_ + 0.5F) {
            const int from = ExperienceLevel(xp_, base, bump), to = ExperienceLevel(xp, base, bump);
            change_ = ExperienceChange{static_cast<std::uint32_t>(from), static_cast<std::uint32_t>(to), xp - xp_,
                                       LevelFraction(xp_, from, base, bump), LevelFraction(xp, to, base, bump), ++sequence_};
        }
        if (!seen_ || xp >= xp_ + 0.5F || xp < xp_) xp_ = xp;
        seen_ = true;
        return change_;
    }
    void Clear() { *this = {}; }

private:
    std::optional<ExperienceChange> change_;
    std::uint32_t sequence_{};
    float xp_{};
    bool seen_{};
};

// [DamageNumbers] sColor: "red" uses the game's warning colour; anything else ("hud") the HUD colour.
inline bool RedDamageNumbers(std::string_view value) { return value == "red"; }

// FO4's AP meter (HUDActionPointMeter::SetPercent, HUDComponentBase::UpdateDisplayObject): shown while AP is below its
// maximum, and for iHUDElementDisplayTime after any change; it fades in and out at fDefaultFadePerSecond. Run from the
// AP value so a sprint drain shows the meter even when the stock widget's alpha does not move.
struct MeterFade {
    float alpha = 0, hold = 0, last = 1;
    float Advance(float value, float delta, float holdSeconds, float perSecond)
    {
        const bool forced = value < 1;
        if (forced || value != last) hold = holdSeconds;
        last = value;
        const bool visible = forced || hold > 0;
        hold = std::max(0.0F, hold - delta);
        alpha = std::clamp(alpha + (visible ? perSecond : -perSecond) * delta, 0.0F, 1.0F);
        return alpha;
    }
};

// [Status] fLimbFigureSeconds: FO4 (FlashVaultBoyCondition::UpdateDisplayObject) keeps the crippled-limb Vault Boy up
// for as long as a limb is crippled and brings it back whenever the crippled set changes. Above 0, it hides after that
// many seconds of an unchanged crippled set; a heal leaves it to FO4's own linger and fade.
struct LimbFigureHide {
    std::uint32_t crippled = 0;
    float shown = 0;
    bool Advance(std::uint32_t mask, float delta, float seconds)
    {
        if (mask != crippled) {
            crippled = mask;
            shown = 0;
        } else {
            shown += delta;
        }
        return seconds > 0 && mask != 0 && shown >= seconds;
    }
};

// The alphas a frame's elements draw at. `alpha` is the Contextual HUD's (while it is off, 0 for a hidden
// element, else 1). With it off the FO4 style keeps FO4's own fades (`stock`) of what is not hidden; otherwise every element it covers takes its alpha,
// and on, the styles' own meter fades stand down. Enemy, stealth, crit and the rollover stay FO4's.
inline hud::Fades ElementFades(hud::Fades stock, bool fo4, bool contextualOn, const std::array<float, contextual::kElements>& alpha)
{
    using contextual::Element;
    const auto at = [&](Element element) { return alpha[contextual::Index(element)]; };
    auto fades = stock;
    const auto take = [&](float& fade, Element element) { fade = fo4 && !contextualOn ? std::min(fade, at(element)) : at(element); };
    take(fades.hp, Element::Health);
    take(fades.rads, Element::Rads);
    take(fades.ap, Element::ActionPoints);
    take(fades.ammo, Element::Ammo);
    take(fades.overheat, Element::Ammo);
    take(fades.condition, Element::Condition);
    take(fades.explosives, Element::Grenades);
    take(fades.needs, Element::Needs);
    take(fades.effects, Element::Effects);
    take(fades.magicka, Element::Magicka);
    take(fades.compass, Element::Compass);
    take(fades.quests, Element::Quests);
    take(fades.xp, Element::Experience);
    if (!fo4 || contextualOn) fades.native = !contextualOn;
    return fades;
}

// Seated in a vehicle (FO4's VertibirdMode: a vertibird ride, a B21_Vehicles car) the vehicle's own meters take the
// bottom right, so the right group stays out; health, quests and XP stay. A vertibird ride's own button hints sit where
// the compass would (`compass` false).
inline hud::Fades RidingFades(hud::Fades fades, bool compass)
{
    for (auto* fade : {&fades.ap, &fades.ammo, &fades.overheat, &fades.condition, &fades.explosives, &fades.effects, &fades.needs})
        *fade = 0;
    if (!compass) fades.compass = 0;
    return fades;
}

// Through a scope (FO4's ScopeMenu HUD mode) the scope's own art keeps the screen and FO4 hides its compass and every
// widget the mode turns off; the native HUD shows only what FO4 still would. `stock` is FO4's widget fades (HudCapture):
// a hidden stock widget hides its element, and the parts with no widget of their own follow the group they sit in. The AP
// meter and the needs keep their own fades: FO4's AP meter also fades out whenever AP is full, god mode's included.
inline hud::Fades ScopeFades(hud::Fades fades, const hud::Fades& stock)
{
    const auto follow = [](float& fade, float shown) { if (shown <= 0) fade = 0; };
    follow(fades.hp, stock.hp);
    follow(fades.rads, stock.rads);
    follow(fades.magicka, stock.hp);
    follow(fades.ammo, stock.ammo);
    follow(fades.overheat, stock.ammo);
    follow(fades.condition, stock.ammo);
    follow(fades.explosives, stock.explosives);
    follow(fades.effects, stock.effects);
    follow(fades.enemy, stock.enemy);
    follow(fades.stealth, stock.stealth);
    follow(fades.crit, stock.crit);
    fades.compass = fades.quests = 0;
    return fades;
}

inline std::string HealthText(float current, float maximum)
{
    if (!std::isfinite(current) || !std::isfinite(maximum) || maximum <= 0) return {};
    return std::to_string(std::lround(std::max(0.0F, current))) + "/" + std::to_string(std::lround(maximum));
}

// ExamineMenu's resistance frames (Nameplates.cpp's catalog): 1 ballistic, 2 poison, 3 fire, 4 energy, 5 cold,
// 6 radiation. Damage types without a frame have no icon and stay off the card. Resistances draw with
// their own art (resist.*; ballistic is a shield, not the damage crosshair).
inline std::string ResistanceKey(int frame)
{
    static constexpr std::string_view kKeys[]{"resist.ballistic", "resist.poison", "resist.fire", "resist.energy", "resist.cold",
                                              "resist.radiation"};
    return frame >= 1 && frame <= 6 ? std::string(kKeys[frame - 1]) : std::string{};
}

// A damage-over-time effect's icon (DoTIconsManager uses DamageIcons' damage art) from the resistance frame the
// effect is resisted by; an effect no resistance covers is a bleed.
inline std::string DotKey(int frame)
{
    static constexpr std::string_view kKeys[]{"damage.ballistic", "damage.poison", "damage.fire", "damage.energy", "damage.cold",
                                              "damage.radiation"};
    return frame >= 1 && frame <= 6 ? std::string(kKeys[frame - 1]) : std::string("damage.bleed");
}

// Levels 1 Easy, 2 Medium, 3 Difficult, with the boss crown shown apart. Bosses are Difficult, otherwise how far the
// target out-levels the player (Easy from +10, Medium from +20); FO4's own far-above-level skull counts as at least
// Easy. Legendary rank does not change the tier.
inline int EncounterLevel(int targetLevel, int playerLevel, bool bountyBoss, bool engineSkull = false)
{
    if (bountyBoss) return 3;
    const int above = targetLevel - playerLevel;
    const int level = above >= 20 ? 2 : above >= 10 ? 1 : 0;
    return std::max(level, engineSkull ? 1 : 0);
}

// Friendly or neutral actors flagged as bounty bosses get no crown.
inline bool ShowBossMark(bool bountyBoss, bool hostile) { return bountyBoss && hostile; }

// EnemyHealthMeter's frames by standing. Fusion HUD colours neutrals in the friendly gold and allies in the HUD
// colour (StandingColor), so the level box follows the same split.
inline hud::Disposition DispositionOf(nameplates::Standing standing)
{
    return standing == nameplates::Standing::Enemy ? hud::Disposition::Hostile
         : standing == nameplates::Standing::Neutral ? hud::Disposition::Friendly : hud::Disposition::Neutral;
}

// The dim bar behind a nameplate's fill: after a drop the old health holds kHold seconds, then drains to the new one
// over kDrain. Healing moves it with the fill.
class HealthTrail {
public:
    static constexpr double kHold = 0.6, kDrain = 0.5;

    void Sample(float health, double now)
    {
        if (health == to_) return;  // callers sample every frame: an unchanged value must not end the drain
        if (to_ < 0 || health > to_) {
            from_ = to_ = health;
            return;
        }
        from_ = At(now);
        to_ = health;
        start_ = now;
    }

    float At(double now) const
    {
        if (to_ < 0) return -1.0F;
        const double t = std::clamp((now - start_ - kHold) / kDrain, 0.0, 1.0);
        return static_cast<float>(from_ + (to_ - from_) * t);
    }

private:
    float from_{-1}, to_{-1};
    double start_{};
};

// Standing colours: hostile red (0 = the palette's), allies the HUD colour (0) or the custom team colour,
// neutrals `neutral` (yellow, or the colorblind palette's friendly colour).
inline ImU32 StandingColor(nameplates::Standing standing, std::optional<std::uint32_t> teamRgb, ImU32 neutral = hud::Palette{}.friendly)
{
    if (standing == nameplates::Standing::Enemy) return 0;
    if (teamRgb) return IM_COL32((*teamRgb >> 16) & 0xFF, (*teamRgb >> 8) & 0xFF, *teamRgb & 0xFF, 255);
    return standing == nameplates::Standing::Neutral ? neutral : 0;
}

// HUDCrosshair's requested state (StatusHUDCrosshair); states with no baked clip keep FO4's.
inline std::optional<hud::Reticle> ReticleFor(std::string_view state)
{
    if (state == "None") return hud::Reticle::None;
    if (state == "Dot") return hud::Reticle::Dot;
    if (state == "Standard") return hud::Reticle::Standard;
    if (state == "Activate") return hud::Reticle::Activate;
    if (state == "Command") return hud::Reticle::Command;
    return std::nullopt;
}

// The reticle shown for HUDCrosshair's request. FO4 keeps Standard with the weapon holstered; the other styles show
// their centre dot until it is out. [Crosshair] bAlwaysDot turns every shown reticle into the dot.
// bHideHolsteredDot draws nothing instead of the Standard or Dot reticle while holstered, in every style, and wins
// over [Crosshair] bAlwaysDot there.
// bHideCrosshair draws nothing for the aiming reticle (Standard: with the weapon out, FO4's holstered ticks, and the dot
// bAlwaysDot makes of it) and, with bAlwaysDot, for the plain Dot too. bHideDot draws nothing for any plain dot and wins
// over bAlwaysDot. While either hides, bAlwaysDot leaves Activate and Command in their own art, so they stay visible.
inline hud::Reticle ShownReticle(hud::Reticle requested, bool weaponOut, bool alwaysDot, bool fo4Style,
                                bool hideHolsteredDot = false, bool hideCrosshair = false, bool hideDot = false)
{
    using R = hud::Reticle;
    if (requested == R::None) return requested;
    const bool plain = requested == R::Standard || requested == R::Dot;
    if (hideHolsteredDot && !weaponOut && plain) return R::None;
    if (hideCrosshair && plain && alwaysDot) return R::None;
    if (hideCrosshair && requested == R::Standard && (weaponOut || fo4Style)) return R::None;
    const bool keepOwnArt = (hideCrosshair || hideDot) && !plain;
    const bool dot = (alwaysDot && !keepOwnArt) || (requested == R::Standard && !weaponOut && !fo4Style);
    const auto shown = dot ? R::Dot : requested;
    return hideDot && shown == R::Dot ? R::None : shown;
}

// [Crosshair] sFirstPerson / sThirdPerson: Default keeps the toggles above, Drawn adds bHideHolsteredDot, Hidden draws nothing.
enum class CameraCrosshair : int { Default, Drawn, Hidden };
inline CameraCrosshair ParseCameraCrosshair(std::string_view value)
{
    return value == "drawn" ? CameraCrosshair::Drawn : value == "hidden" ? CameraCrosshair::Hidden : CameraCrosshair::Default;
}

// bWeaponReticles: the equipped weapon's kind (core::hud::WeaponReticleKey turns it into the style's crosshair) from its
// instance's type keywords (`has(editorID)`, OMODs' included, so a scope makes a sniper) and whether it is a bow; empty
// when nothing matches. More specific kinds come first: FO4 tags many shotguns, launchers and energy guns Rifle or Pistol too.
template <class Has>
std::string_view WeaponReticle(Has&& has, bool bow = false)
{
    if (bow) return "bow";
    if (has("WeaponTypeShotgun")) return "shotgun";
    if (has("WeaponTypeMissileLauncher") || has("WeaponTypeFatman") || has("WeaponTypeBroadsider") || has("WeaponTypeJunkJet"))
        return "launcher";
    if (has("WeaponTypeLaser") || has("WeaponTypePlasma") || has("WeaponTypeEnergy")) return "laser";
    if (has("WeaponTypeSniper") || has("HasScope") || has("HasScopeRecon")) return "sniper";
    if (has("WeaponTypeHeavyGun") || has("WeaponTypeMinigun") || has("WeaponTypeFlamer")) return "heavy";
    if (has("WeaponTypeAutomatic") || has("WeaponTypeAssaultRifle")) return "automatic";
    if (has("WeaponTypePistol")) return "pistol";
    if (has("WeaponTypeRifle")) return "rifle";
    if (has("WeaponTypeMelee1H") || has("WeaponTypeMelee2H") || has("WeaponTypeUnarmed") || has("WeaponTypeHandToHand"))
        return "melee";
    return {};
}

// HUDCrosshair's radius in 1080-line stage units; `scale` is the clip's scale on HUDMenu's 720-line stage.
inline float CrosshairSpread(double radius, double scale)
{
    const double spread = radius * scale * 1080.0 / 720.0;
    return std::isfinite(spread) && spread >= 0 ? static_cast<float>(spread) : 19.0F;
}

// FloatingQuestMarkerBase children the marker hooks named "B21:<floating frame>[:<inner frame>]", or for FO4 types
// with no floating art, "B21:<FO4 type>" drawn with the compass art.
struct FloatingLook {
    hud::MarkerKind kind;
    std::string icon;  // MarkerKind::Icon only
    hud::MarkerType type;
};

inline std::optional<FloatingLook> FloatingMarker(std::string_view name)
{
    using enum hud::MarkerType;
    using Kind = hud::MarkerKind;
    if (name.starts_with("B21:ActiveQuest"))
        return FloatingLook{name.ends_with(":Main") ? Kind::QuestMain : Kind::Quest, {}, name.starts_with("B21:ActiveQuestDoor") ? QuestDoor : Quest};
    if (name == "B21:Recon") return FloatingLook{Kind::Recon, {}, Recon};
    if (name == "B21:EnemyTargeted") return FloatingLook{Kind::Target, {}, EnemyTargeted};
    if (name == "B21:Enemy") return FloatingLook{Kind::Target, {}, Enemy};
    if (name == "B21:PowerArmorLocMarker") return FloatingLook{Kind::Icon, "compass.powerarmor", PowerArmor};
    if (name == "B21:PlayerSet") return FloatingLook{Kind::Icon, "fo76_PlayerSet", PlayerSet};
    if (name == "B21:Location") return FloatingLook{Kind::Icon, "compass.location", Location};
    if (name == "B21:Teammate") return FloatingLook{Kind::Icon, "compass.teammate", Companion};
    if (name == "B21:Dogmeat") return FloatingLook{Kind::Icon, "compass.pet", Companion};
    return std::nullopt;
}

inline constexpr std::array<std::string_view, 7> kWorldMarkerSettings{"bQuest", "bCustom", "bLocations", "bCompanions",
                                                                     "bPowerArmor", "bEnemies", "bRecon"};
inline constexpr std::size_t WorldMarkerGroup(hud::MarkerType type)
{
    using enum hud::MarkerType;
    switch (type) {
    case Quest:
    case QuestDoor: return 0;
    case PlayerSet: return 1;
    case Location: return 2;
    case Companion: return 3;
    case PowerArmor: return 4;
    case Enemy:
    case EnemyTargeted: return 5;
    case Recon: return 6;
    }
    return 0;
}

// A quest marker on an actor shows QuestNPC; otherwise a mid-distance one with no label shows QuestDistance. Markers
// this far away count as mid-distance and drop their label.
inline constexpr float kQuestMidDistance = 4096.0F;  // one exterior cell

struct FloatingQuestLook {
    hud::MarkerKind kind;
    bool showLabel;
};

inline FloatingQuestLook FloatingQuest(hud::MarkerKind kind, bool actor, double distance)
{
    const bool midDistance = distance >= kQuestMidDistance;
    if (actor) return {hud::MarkerKind::QuestNPC, !midDistance};
    if (midDistance) return {kind == hud::MarkerKind::QuestMain ? kind : hud::MarkerKind::QuestDistance, false};
    return {kind, true};
}

// An ExplosiveIndicator's Arrow_mc rotation and which icon child shows. FO4 turns only the arrow, to the explosive's screen
// angle from the right (degrees, clockwise), and never the indicator clip itself.
inline hud::ExplosiveWarning ExplosiveWarning(double arrowRotation, bool mine, bool car, float alpha = 1.0F, float age = 0.0F)
{
    const double radians = std::isfinite(arrowRotation) ? (arrowRotation + 90.0) * 3.14159265358979 / 180.0 : 0.0;
    return {static_cast<float>(radians), mine ? hud::Explosive::Mine : car ? hud::Explosive::Car : hud::Explosive::Grenade, alpha, age};
}

// A quick-loot entry's 0..1 condition from QuickContainerItemData's currentHealth / maximumHealth (< 0: none).
inline float LootCondition(double current, double maximum)
{
    if (!std::isfinite(current) || !std::isfinite(maximum) || maximum <= 0 || current < 0) return -1.0F;
    return static_cast<float>(std::clamp(current / maximum, 0.0, 1.0));
}

// Quick loot's carry weight ("183/250"); empty while it is unknown.
inline std::string WeightText(float carried, float maximum)
{
    if (!std::isfinite(carried) || !std::isfinite(maximum) || carried < 0 || maximum <= 0) return {};
    return std::to_string(std::lround(carried)) + "/" + std::to_string(std::lround(maximum));
}

// The engine brackets QuickContainerWidget (bracketsVisible) only for a list the player loots; a workbench, crafting
// station or other furniture prompt is the title and its buttons, with no frame and no carry weight.
inline std::string LootWeightText(bool bracketed, float carried, float maximum)
{
    return bracketed ? WeightText(carried, maximum) : std::string{};
}

// The native HUD counts as drawing while it drew one of the last 30 published HUD frames (`stamp`, 0 = never).
// Counted in frames, not time: a screenshot or capture stalls Present for longer than any timeout.
inline bool RecentlyDrawn(std::uint32_t stamp, std::uint32_t published) { return stamp != 0 && published - stamp < 30; }

// A published frame the render thread cannot have drawn yet counts as drawn, so FO4's stock parts are leased from the
// first world frame: the first frame of a run, and every frame of a fade (fusionui draws no overlay while FaderMenu
// is up). Waiting for a confirmed draw showed FO4's HUD through the fade-in after a load, then flashed to the native one.
inline bool DrawnOnPublish(bool shown, bool wasShown, bool fading) { return shown && (!wasShown || fading); }

}
