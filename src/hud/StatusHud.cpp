#include "pch.h"
#include <filesystem>
#include <fstream>
#include "hud/StatusHud.h"
#include "hud/MessageFeed.h"
#include "hud/Mwb.h"
#include "messagebox/core/MessageBox.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "core/OverlayStyles.h"
#include "core/StockNotices.h"
#include "core/Ba2Names.h"
#include "core/ItemMark.h"
#include "core/HoverCardRules.h"
#include "core/ItemCondition.h"
#include "hud/ClockWidget.h"
#include "hud/DeathTracker.h"
#include "hud/Crosshair.h"
#include "hud/CrosshairTargetRules.h"
#include "hud/CompassRelations.h"
#include "hud/Currency.h"
#include "lists/Corpses.h"
#include "lists/CorpseHighlight.h"
#include "hud/DamageNumbers.h"
#include "hud/HitEvents.h"
#include "hud/AidUse.h"
#include "hud/HealHotkey.h"
#include "hud/PowerArmorHud.h"
#include "core/FusionCoreRules.h"
#include "core/HealRules.h"
#include "hud/HudCapture.h"
#include "hud/HudLayoutMenu.h"
#include "core/ItemIconCatalogs.h"
#include "hud/HudRules.h"
#include "hud/HudWidgets.h"
#include "core/NeedReadouts.h"
#include "hud/HoverItem.h"
#include "hud/ItemIcons.h"
#include "hud/ItemTint.h"
#include "hud/Magicka.h"
#include "hud/MarkerHooks.h"
#include "hud/Nameplates.h"
#include "hud/Overlay.h"
#include "hud/Pickups.h"
#include "hud/Pull.h"
#include "hud/Rewards.h"
#include "hud/ButtonBar.h"
#include "hud/QuestTrackerRules.h"
#include "hud/Settings.h"
#include "hud/Style.h"
#include "lists/ItemSorter.h"
#include "lists/Lists.h"
#include "lists/Parts.h"
#include "pipboy/core/QuestCategory.h"
#include "fnvui/FnvGameData.h"
#include "fnvui/core/FnvGameRules.h"
#include "GameIDs.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/InputFlags.h"
#include "fusionhud/ViewYaw.h"
#include "fusionui/fo4/Hud.h"
#include "fusionui/fo4/HudGame.h"
#include "fusionui/fo4/MenuRefs.h"
#include "fusionui/screens/Style.h"
#include <RE/B/BGSQuestInstanceText.h>
#include <RE/E/ExtraHealth.h>
#include <RE/P/PowerArmor.h>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <format>
#include <map>
#include <mutex>
#include <numbers>
#include <optional>

namespace fusionhud::statushud {
namespace {
namespace menurefs = fusionui::fo4::menurefs;
using Value = Scaleform::GFx::Value;
using Movie = Scaleform::GFx::Movie;
using Advance = void (*)(RE::IMenu*, float, std::uint64_t);
using Clock = std::chrono::steady_clock;
Advance originalAdvance{};
std::atomic_bool loaded{}, queued{}, tracking{}, healthEnabled{true}, objectivePopups{};
std::atomic_bool quickLootEnabled{true}, quickLootStats{}, quickLootFit{true}, quickLootEmptyRow{true}, crosshairEnabled{true}, alwaysDot{}, hideHolsteredDot{}, hideCrosshair{}, hideDot{}, weaponReticles{};
std::atomic_int hitMarkerStyle{}, crosshairSet{}, crosshairFirstPerson{}, crosshairThirdPerson{};
std::atomic_bool killMarkers{true};
// [WorldMarkers] per hudrules::WorldMarkerGroup; a hidden group is still leased, so it shows nowhere.
std::array<std::atomic_bool, hudrules::kWorldMarkerSettings.size()> worldMarkersShown{true, true, true, true, true, true, true};
std::atomic<float> questMarkerDistance{};
std::mutex crosshairMutex;
std::string weaponReticle;
std::atomic_bool itemHoverDetails{true}, itemHoverStats{true}, cardValuePerWeight{true}, cardAmmo{true};
std::atomic_bool advancedCompass{};
// Main thread: the Contextual HUD settings and the triggers it samples.
std::mutex contextualMutex;
contextual::Settings contextualSettings;
std::atomic_bool playerReloading{}, playerAttacking{}, playerSprinting{}, playerInCombat{};
std::atomic_uint32_t equippedWeaponId{};
std::atomic_bool hpFull{true}, apFull{true};
std::atomic<float> crosshairAlpha{1}, hintBarAlpha{1};  // UI thread writes, any thread reads
std::atomic_bool hideAmmo{}, hideGrenades{}, hideNeeds{}, dynamicGrenadeIcon{true}, quickLootHidden{};
std::atomic_bool showAmmoName{}, showGrenadeName{};
std::atomic_bool questDetails{true}, dotIcons{true}, healthBarSegments{true}, edgeHitFlash{true}, healPopup{true}, stockWidgets{true}, powerArmorNormalHud{};
std::atomic<float> limbFigureSeconds{};
std::mutex dotMutex;
std::vector<std::string> playerDots, targetDots;
std::uint32_t targetDotsId{};
std::atomic_bool compassPowerArmor{}, compassLocationNames{}, compassQuestLabels{}, compassEnemyDistance{}, compassEnemyNames{}, compassEnemyLevels{}, compassChevrons{}, locationIcons{};
std::atomic_bool compassShowDistances{true};
std::atomic<hudrules::HeightArrows> compassHeightArrows{hudrules::HeightArrows::kOff};
std::atomic<hudrules::DistanceUnits> distanceUnits{hudrules::DistanceUnits::kMetric};
std::atomic<ImU32> compassTeamColor{}, compassAllyColor{}, compassNeutralColor{};
std::atomic<bool> compassTeamOwn{}, compassAllyOwn{};  // a color the player picked for these dots
std::atomic<float> shadowOpacity{1};
std::atomic_bool redDamageNumbers{}, bounceDamageNumbers{};
std::atomic<float> damageNumberScale{1};
std::atomic_bool notificationsEnabled{true}, locationEnabled{true};
std::atomic_bool conversationMode{};  // HUDMenu is in a conversation's HUD mode
std::atomic_bool subtitlesEnabled{true}, generalSubtitles{true}, dialogueSubtitles{true};
std::atomic_bool experienceEnabled{true};
struct PlayerExperience { int level = -1; float xp{}; int base = 200, bump = 75; };
std::mutex experienceMutex;
PlayerExperience playerExperience;  // main thread
// Read on the main thread (Sample, Track) for the HUDMenu advance, which the UI thread runs while the main thread
// changes these objects.
std::atomic_uint32_t crippledLimbs{};
std::atomic_int playerLevel{1};
std::mutex placeMutex;
std::pair<std::string, std::string> currentPlace;
struct ActivateTarget {
    RE::ObjectRefHandle pick;
    bool crime{};
};
std::mutex trackMutex;
ActivateTarget activateTarget;
std::optional<helmetdial::Dial> compassDial;
float compassNorth{};  // radians
notices::Prefixes noticePrefixes;
notices::StockNotice questNotice;  // UI thread
notices::MoviePairing moviePairing;  // UI thread
notices::ProviderWording providerWording;  // UI thread
std::atomic_bool crosshairHostile{}, weaponOut{}, firstPersonCamera{};
using PreDisplay = void (*)(RE::IMenu*);
PreDisplay originalPreDisplay{};
std::atomic<float> carryWeight{-1}, maxCarryWeight{-1};
std::atomic_bool carryWeightOutsideSurvival{};
std::atomic<float> carryWeightNear{0.9F}, carryWeightAlpha{1};
std::atomic_bool hudReady{};
// UI thread. Whether the frame has ever drawn: power armor's own HUD hides only behind a frame that draws (another HUD
// mod can leave the capture nothing to read). It stays set under menus (the Quick-Boy) that keep the frame from drawing.
bool frameDrawn{};
bool modalHid{};  // FO4's own HUD is hidden under a FusionUI modal or another mod's screen
std::atomic_bool rewardsShown{};
std::atomic_bool stockQuestNotices{};
std::atomic_bool messagesDrawn{};
std::atomic_bool apDrawn{};
std::atomic_uint64_t epoch{};
std::atomic<float> durability{-1};
std::atomic<float> leftDurability{-1};
std::atomic_bool ammoDrawn{};
std::atomic_int explosiveCount{-1};
std::atomic_bool explosiveMine{};
struct EffectIcon { std::string icon; bool negative; float remaining; };
std::mutex effectMutex;
std::vector<EffectIcon> effectIcons;
std::vector<int> effectStacks;
std::vector<std::string> replacedEffectCategories;
struct IconKeyword { std::uint32_t id; const char* icon; const RE::BGSKeyword* keyword; };
std::array<IconKeyword, 2> iconKeywords{{{0x249F30, "DrinkSodaIcon", nullptr}, {0x0F4AED, "DrinkGenericIcon", nullptr}}};
std::mutex weaponIconMutex;
float conditionThreshold{}, leftConditionThreshold{};
fusionui::screens::hud::ConditionLabel conditionLabel{};
bool conditionPercent{}, conditionSwap{}, conditionNewVegas{};
std::vector<fusionui::screens::hud::IconRun> weaponRuns;
int weaponRunsGrid{};
std::vector<fusionui::screens::hud::IconRun> conditionArt;
std::vector<fusionui::screens::hud::IconRun> leftConditionArt;
std::vector<fusionui::screens::hud::IconRun> equippedArt;
std::mutex teamWeaponMutex;
std::vector<std::uint32_t> teamWeaponActors;
std::map<std::uint32_t, std::vector<fusionui::screens::hud::IconRun>> teamWeapons;
std::optional<hudrules::LeftGun> leftGun;
std::vector<fusionui::screens::hud::IconRun> explosiveRuns;
std::string ammoName, explosiveName;
std::atomic<float> feral{-1};
std::atomic<float> glow{};
std::atomic<float> hunger{-1}, thirst{-1}, hygiene{-1};
std::atomic<float> scriptHygiene{-1};  // FusionHUD:Needs.SetHygiene, until the next load
// Readouts in °F and mph (core/NeedReadouts.h); NaN is none. The script's last until the next load.
std::atomic<float> bodyTemperature{NAN}, ambientTemperature{NAN}, windSpeed{NAN};
std::atomic<float> scriptBodyTemperature{NAN}, scriptAmbientTemperature{NAN}, scriptWindSpeed{NAN};
std::atomic_bool readoutCelsius{}, readoutKmh{};
std::atomic<fusionhud::readouts::Show> showHygiene{}, showBodyTemperature{}, showAmbientTemperature{}, showWindSpeed{};
std::atomic_int readoutUnits{};  // [Status] sTemperatureUnits: 0 auto, 1 imperial, 2 metric
std::atomic_int sleepLevel{-1};
std::atomic_bool needsActive{};
std::atomic<float> hpPercent{-1}, radsPercent{-1}, apPercent{-1}, fatiguePercent{}, healingPercent{};
std::atomic<float> coreCharge{-1};
std::atomic<int> coreCount{};
std::atomic_bool insideArea{};
Clock::time_point nextSample{};
std::mutex questMutex;
questtracker::Tracker questTracker;
std::vector<questtracker::Quest> questRows;
std::map<std::uint32_t, std::string> floatingObjectiveTexts;
std::map<std::uint32_t, CompassObjective> compassObjectives;
std::vector<std::uint32_t> mainQuestTargets;
struct Encounter { RE::TESFormID id; std::string name; float health; };
struct CombatMeters {
    bool enemyHostile{true}, enemyBoss{};
    int enemyLevel{-1}, enemyRank{};
    std::uint32_t enemyId{};
    std::vector<Encounter> encounters;
    std::optional<overlay::WorldPoint> enemyWorld;
    // The vehicle the target and the player ride: its health 0..1, < 0 none (FUSIONHUD_ACTOR_VEHICLE).
    float enemyVehicle{-1}, playerVehicle{-1};
};
std::mutex combatMutex;
CombatMeters combatMeters;

double Number(const Value& object, const char* name, double fallback = 0)
{
    Value value;
    if (object.GetMember(name, &value)) {
        if (value.IsNumber()) return value.GetNumber();
        if (value.IsInt()) return value.GetInt();
        if (value.IsUInt()) return value.GetUInt();
    }
    return fallback;
}

bool Boolean(const Value& object, const char* name)
{
    Value value;
    return object.GetMember(name, &value) && value.IsBoolean() && value.GetBoolean();
}

// Never destroyed, so no Scaleform call runs at exit. UI thread.
struct Leased {
    double generation{};
    hudrules::LeaseSet<Value> clips;
};
Leased& hudLeases = *new Leased;
Leased& armorLeases = *new Leased;
constexpr auto kGeneration = "B21_StatusHUDGeneration";

// The movie's root and the generation stamped on it, one no other movie had (0: none). We hold no reference on a movie
// (CommonLib's Scaleform AddRef is not atomic), so a lease from another generation may belong to one that is gone
// (PowerArmorHUDMenu closes with the armor).
double Generation(Movie* movie, Value& root, bool stamp = true)
{
    static double last{};
    if (!movie || !movie->GetVariable(&root, "root") || !root.IsDisplayObject()) return 0;
    if (const double generation = Number(root, kGeneration); generation > 0 || !stamp) return generation;
    return root.SetMember(kGeneration, Value{last + 1}) ? ++last : 0;
}

bool SetAlpha(Value& clip, double alpha) { return clip.IsDisplayObject() && clip.SetMember("alpha", Value{alpha}); }

void Restore(Leased& leased, double generation)
{
    if (leased.clips.held.empty()) return;
    if (generation > 0 && generation == leased.generation) return leased.clips.Restore(SetAlpha);
    // shortcut: handles from a movie that may be gone are never released (a few bytes each time a menu closes while
    // leased); hold the menu alive across frames if that ever adds up.
    static_cast<void>(new std::vector(std::move(leased.clips.held)));
    leased.clips.held.clear();
}

bool Lease(Leased& leased, double generation, const std::vector<Value>& clips)
{
    if (generation <= 0) return false;
    for (const auto& clip : clips) if (!clip.IsDisplayObject()) return false;
    Restore(leased, generation);
    leased.generation = generation;
    return leased.clips.Lease(clips, [](const Value& clip) { return Number(clip, "alpha", 1); }, SetAlpha);
}

struct Leases {
    bool frame{}, hold{}, objectivePopup{};
    bool rollover{}, quickLoot{}, crosshair{}, explosives{}, floating{}, rewardNotice{}, enemyMeter{};
    bool messages{}, objectives{}, location{}, subtitles{}, vaultBoys{}, experience{}, levelUpMovie{}, perkVaultBoy{};
    bool fatigue{}, flashlight{}, tutorial{}, powerArmorWarning{}, limbFigure{};
    bool powerArmor{}, condition{};
    hudcapture::Found found;
};

// The stock parts the native HUD replaces, hidden only while it draws. The frame's meters are leased together or
// not at all; each extra part's clip is optional, so a HUD mod that renamed one keeps FO4's for that part only
// (HudCapture logs it).
bool Suppress(double generation, Value& root, const Leases& leases)
{
    Value left, right, bottom, compass, top, center;
    if (!root.GetMember("LeftMeters_mc", &left) || !root.GetMember("RightMeters_mc", &right) ||
        !root.GetMember("BottomCenterGroup_mc", &bottom) || !bottom.GetMember("CompassWidget_mc", &compass) ||
        !root.GetMember("TopCenterGroup_mc", &top) || !root.GetMember("CenterGroup_mc", &center)) return false;
    std::vector<Value> clips;
    if (leases.frame) {
        // The widgets' children, not the widgets: HUDComponentBase fades a widget by stepping its own alpha
        // (ModifyAlpha), which a lease on it would freeze, and the FO4 style follows those fades. The compass widget's
        // children are the four named holders.
        for (auto& [parent, names] : {std::pair{&left, std::vector{"HPMeter_mc", "RadsMeter_mc"}},
                 std::pair{&right, hudrules::RightFrameClips(leases.powerArmor)},
                 std::pair{&compass, std::vector{"CompassBar_mc", "CompassBGHolder_mc", "OtherMarkerHolder_mc", "QuestMarkerHolder_mc"}},
                 std::pair{&top, std::vector{"EnemyHealthMeter_mc", "StealthMeter_mc"}}, std::pair{&bottom, std::vector{"CritMeter_mc"}}})
            for (const char* name : names) {
                Value clip;
                if (!parent->GetMember(name, &clip) || !clip.IsDisplayObject()) return false;
                if (parent == &compass) {
                    if (std::string_view{name} != "CompassBar_mc") clips.push_back(clip);
                    else if (const auto& parts = leases.found.compassBar) clips.insert(clips.end(), parts->begin(), parts->end());
                    else hudcapture::StockParts(clip, 1, clips);
                    continue;
                }
                for (std::uint32_t i = 0, count = static_cast<std::uint32_t>(Number(clip, "numChildren")); i < count; ++i) {
                    Value child;
                    const Value index{i};
                    if (clip.Invoke("getChildAt", &child, &index, 1) && child.IsDisplayObject()) clips.push_back(child);
                }
            }
        Value optional;
        // Native Equipment Condition's weapon bar, while our meter shows the same condition. Its children, as that mod fades
        // the bar itself.
        if (const Value bar{"NEC_Condition_mc"}; leases.condition && right.Invoke("getChildByName", &optional, &bar, 1) && optional.IsDisplayObject())
            for (std::uint32_t i = 0, count = static_cast<std::uint32_t>(Number(optional, "numChildren")); i < count; ++i) {
                Value child;
                const Value index{i};
                if (optional.Invoke("getChildAt", &child, &index, 1) && child.IsDisplayObject()) clips.push_back(child);
            }
        if (!leases.powerArmor && right.GetMember("OverheatMeter_mc", &optional) && optional.IsDisplayObject()) clips.push_back(optional);
        if (leases.hold) {
            // Its children too, so FO4's fade of the rollover keeps running for the FO4 style.
            if (!center.GetMember("RolloverWidget_mc", &optional) || !optional.IsDisplayObject()) return false;
            for (std::uint32_t i = 0, count = static_cast<std::uint32_t>(Number(optional, "numChildren")); i < count; ++i) {
                Value child;
                const Value index{i};
                if (optional.Invoke("getChildAt", &child, &index, 1) && child.IsDisplayObject()) clips.push_back(child);
            }
        }
        // The quest tracker shows an objective change, so the objective popup is leased too. Optional, so a HUD without
        // the clip keeps the rest of the replacement.
        Value notifications;
        if (leases.objectivePopup && root.GetMember("HUDNotificationsGroup_mc", &notifications) &&
            notifications.GetMember("ObjectiveUpdates_mc", &optional) && optional.IsDisplayObject())
            clips.push_back(optional);
    }
    const auto add = [&](Value& parent, const char* name) {
        Value clip;
        if (parent.GetMember(name, &clip) && clip.IsDisplayObject()) clips.push_back(clip);
    };
    if (Value widget; leases.rollover && !(leases.frame && leases.hold) && center.GetMember("RolloverWidget_mc", &widget) && widget.IsDisplayObject()) {
        // Its children, so FO4's fade of the widget keeps running.
        for (std::uint32_t i = 0, count = static_cast<std::uint32_t>(Number(widget, "numChildren")); i < count; ++i) {
            Value child;
            const Value index{i};
            if (widget.Invoke("getChildAt", &child, &index, 1) && child.IsDisplayObject()) clips.push_back(child);
        }
    }
    if (leases.quickLoot) add(center, "QuickContainerWidget_mc");
    if (leases.crosshair) {
        // HUDFramework sets root.HUDFramework and parents its widgets under the crosshair in power armor and once a
        // workshop menu has opened.
        Value framework, crosshair;
        const bool hosting = root.GetMember("HUDFramework", &framework) && framework.IsDisplayObject();
        if (!center.GetMember("HUDCrosshair_mc", &crosshair) || !crosshair.IsDisplayObject() ||
            !hudcapture::CrosshairArt(crosshair, hosting, clips))
            add(center, "HUDCrosshair_mc");
        add(center, "HitIndicator_mc");
    }
    if (leases.explosives) add(center, "ExplosiveIndicatorBase_mc");
    if (leases.enemyMeter && !leases.frame) add(top, "EnemyHealthMeter_mc");
    Value notifications;
    if (root.GetMember("HUDNotificationsGroup_mc", &notifications) && notifications.IsDisplayObject()) {
        // QuestVaultBoy_mc keeps playing: the quest's own Vault Boy SWF still belongs to the banner.
        if (leases.rewardNotice) add(notifications, "QuestUpdates_mc");
        if (leases.messages) add(notifications, "Messages_mc");
        if (leases.objectives && !(leases.frame && leases.objectivePopup)) add(notifications, "ObjectiveUpdates_mc");
    }
    if (leases.location) {
        Value location;
        if (left.GetMember("LocationText_mc", &location) && location.IsDisplayObject()) clips.push_back(location);
    }
    // Its children, not the widget: HUDSubtitleText is a HUDComponentBase, and a HUD mode change (ProcessMessage, between
    // two advances) sets its alpha outright and ends its fade, so restoring a lease taken mid fade-in left the subtitles
    // dim, typically on a conversation's first line.
    if (Value subtitles; leases.subtitles && bottom.GetMember("SubtitleText_mc", &subtitles) && subtitles.IsDisplayObject())
        for (std::uint32_t i = 0, count = static_cast<std::uint32_t>(Number(subtitles, "numChildren")); i < count; ++i) {
            Value child;
            const Value index{i};
            if (subtitles.Invoke("getChildAt", &child, &index, 1) && child.IsDisplayObject()) clips.push_back(child);
        }
    if (leases.experience && notifications.IsDisplayObject()) add(notifications, "XPMeter_mc");
    if (leases.vaultBoys) {
        if (notifications.IsDisplayObject()) add(notifications, "QuestVaultBoy_mc");
        if (!leases.levelUpMovie) add(bottom, "PerkVaultBoy_mc");
    } else if (leases.perkVaultBoy) {
        add(bottom, "PerkVaultBoy_mc");
    }
    // Its children, as for the warning below: HUDConditionBoyWidget's own alpha is FO4's fade.
    if (Value group, figure; leases.limbFigure && root.GetMember("TopRightGroup_mc", &group) &&
                             group.GetMember("VaultBoyCondition_mc", &figure) && figure.IsDisplayObject())
        for (std::uint32_t i = 0, count = static_cast<std::uint32_t>(Number(figure, "numChildren")); i < count; ++i) {
            Value child;
            const Value index{i};
            if (figure.Invoke("getChildAt", &child, &index, 1) && child.IsDisplayObject()) clips.push_back(child);
        }
    if (leases.fatigue) add(right, "FatigueWarning_mc");
    if (leases.flashlight) add(right, "FlashLightWidget_mc");
    // Its children too, as for the tutorial: HUDPowerArmorLowBatterWarningText fades the widget by its own alpha.
    if (Value warning; leases.powerArmorWarning && right.GetMember("PowerArmorLowBatteryWarning_mc", &warning) && warning.IsDisplayObject())
        for (std::uint32_t i = 0, count = static_cast<std::uint32_t>(Number(warning, "numChildren")); i < count; ++i) {
            Value child;
            const Value index{i};
            if (warning.Invoke("getChildAt", &child, &index, 1) && child.IsDisplayObject()) clips.push_back(child);
        }
    // Its children, not the widget: HUDTutorialText (a HUDComponentBase) writes the widget's own alpha every frame, which
    // overrode a lease on it and left the stock line up; the native popup reads that alpha.
    if (Value tutorial; leases.tutorial && notifications.IsDisplayObject() && notifications.GetMember("TutorialText_mc", &tutorial) &&
                        tutorial.IsDisplayObject())
        for (std::uint32_t i = 0, count = static_cast<std::uint32_t>(Number(tutorial, "numChildren")); i < count; ++i) {
            Value child;
            const Value index{i};
            if (tutorial.Invoke("getChildAt", &child, &index, 1) && child.IsDisplayObject()) clips.push_back(child);
        }
    if (const auto& found = leases.found; leases.floating) {
        clips.insert(clips.end(), found.floating.begin(), found.floating.end());
        // Compared before it is formatted: this runs every frame.
        static std::tuple<int, int, std::string> last{-1, -1, {}};
        if (std::tie(found.floatingShown, found.floatingLeased, found.floatingUnleased) != last) {
            last = {found.floatingShown, found.floatingLeased, found.floatingUnleased};
            spdlog::info("status HUD: stock floating markers {} shown, {} hidden for the native HUD;{}", found.floatingShown, found.floatingLeased,
                         found.floatingUnleased.empty() ? " none left" : found.floatingUnleased);
        }
    }
    return !clips.empty() && Lease(hudLeases, generation, clips);
}

// In power armor PowerArmorHUDMenu draws FO4's compass markers over the native compass. Only the
// holders are leased: the widget's own alpha is HUDComponentBase's fade, and the engine never
// writes the holders' alpha, so the lease holds across that menu's own advance.
bool SuppressPowerArmorCompass(double generation, Value& root)
{
    Value compass;
    if (!root.GetMember("CompassWidget_mc", &compass)) return false;
    std::vector<Value> clips;
    for (const char* name : {"CompassBar_mc", "CompassBGHolder_mc", "OtherMarkerHolder_mc", "QuestMarkerHolder_mc"}) {
        clips.emplace_back();
        if (!compass.GetMember(name, &clips.back())) return false;
    }
    return Lease(armorLeases, generation, clips);
}

// FO4's two Vault Boy clips (Shared.AS3.VaultBoyImageLoader): the quest one plays from its top left, the perk one
// about its centre. The game loads and plays the SWF in them; the HUD only moves and recolours the clip.
constexpr std::array<std::pair<const char*, const char*>, 2> kVaultBoyClips{{
    {"HUDNotificationsGroup_mc", "QuestVaultBoy_mc"},
    {"BottomCenterGroup_mc", "PerkVaultBoy_mc"},
}};
// VaultBoyTarget's slot for the crippled-limb Vault Boy (TopRightGroup_mc.VaultBoyCondition_mc), which never moves.
constexpr std::size_t kConditionBoy = kVaultBoyClips.size();
constexpr std::size_t kGrenadeBox = kConditionBoy + 1, kTutorialBox = kConditionBoy + 2, kRollover = kConditionBoy + 3;

constexpr std::array<std::pair<const char*, const char*>, 4> kVaultBoySaved{{
    {"x", "B21X"}, {"y", "B21Y"}, {"scaleX", "B21SX"}, {"scaleY", "B21SY"},
}};

bool VaultBoyClip(Value& root, std::size_t index, Value& clip)
{
    Value group;
    return root.GetMember(kVaultBoyClips[index].first, &group) && group.GetMember(kVaultBoyClips[index].second, &clip) &&
           clip.IsDisplayObject();
}

float QuestMovieAlpha(Value& root)
{
    Value clip, image;
    if (!VaultBoyClip(root, 0, clip) || !Boolean(clip, "visible") || !clip.GetMember("VaultBoyImageInternal_mc", &image) ||
        !Boolean(image, "visible") || Number(image, "numChildren") <= 0)
        return 0;
    return static_cast<float>(std::clamp(Number(clip, "alpha"), 0.0, 1.0));
}

bool VaultBoyPlaying(Value& root)
{
    for (std::size_t i = 0; i < kVaultBoyClips.size(); ++i) {
        Value clip, image;
        if (VaultBoyClip(root, i, clip) && Number(clip, "alpha") > 0 && clip.GetMember("VaultBoyImageInternal_mc", &image) &&
            Boolean(image, "visible"))
            return true;
    }
    return false;
}

// The HUDComponentBase HUDMenu built over a clip: its ShaderFX holds FO4's tint (the colour quads that grey the movie,
// plus the clip's cxform) and the shaded box behind it. Found by a marker member, since only the flash object is shared.
RE::BSGFxShaderFXTarget* VaultBoyTarget(RE::HUDMenu& menu, Value& clip, std::size_t index)
{
    static RE::HUDMenu* cachedMenu{};
    static std::array<RE::BSGFxShaderFXTarget*, kRollover + 1> cached{};
    if (cachedMenu != &menu) {
        cachedMenu = &menu;
        cached = {};
    }
    const auto marked = [&](RE::BSGFxShaderFXTarget* target) {
        Value mark;
        return target && target->IsObject() && target->GetMember("B21VaultBoy", &mark) && mark.IsUInt() && mark.GetUInt() == index + 1;
    };
    // A save load releases the components' flash objects under the same menu, and the repaint BeforeLoad queues runs in
    // between: a target is usable only while the menu still owns it and it still holds its object (with a provider panel
    // up at the load, CreateAndSetFiltersToHUD read a null ObjectInterface). The load can also put another component at
    // the same address, so the clip's mark is asked for again.
    if (auto*& hit = cached[index]) {
        const bool owned = std::ranges::any_of(menu.hudObjects, [&](const auto& object) { return static_cast<void*>(object.get()) == hit; });
        if (owned && marked(hit)) return hit;
        hit = nullptr;
    }
    clip.SetMember("B21VaultBoy", Value{static_cast<std::uint32_t>(index + 1)});
    for (auto& object : menu.hudObjects) {
        // HUDComponentBase derives from BSGFxShaderFXTarget first.
        auto* target = reinterpret_cast<RE::BSGFxShaderFXTarget*>(object.get());
        if (marked(target)) return cached[index] = target;
    }
    return nullptr;
}

// FO4's own colour of its activate prompt, set in the same HUD update as the name and kept while the prompt fades: the
// crosshair (CrimeToActivate) can already be on the next thing. nullopt when the widget is not found.
std::optional<bool> StockPromptCrime(RE::HUDMenu& menu, Value& root)
{
    Value center, widget;
    if (!root.GetMember("CenterGroup_mc", &center) || !center.GetMember("RolloverWidget_mc", &widget) || !widget.IsDisplayObject())
        return std::nullopt;
    const auto* target = VaultBoyTarget(menu, widget, kRollover);
    return target ? std::optional{target->HUDColorType == RE::HUDColorTypes::kWarningColor} : std::nullopt;
}

// HUDCompassBase::fCompassRadius (+0x560 on OG 1.10.163 and AE 1.11.240), found like VaultBoyTarget and checked by its
// CompassBar_mc target at +0x100: the radius the engine placed every marker with. 0 when not found.
double EngineCompassRadius(RE::HUDMenu& menu, Value& root)
{
    static RE::HUDMenu* cachedMenu{};
    static double cached{};
    if (cachedMenu == &menu && cached > 0) return cached;
    cachedMenu = &menu;
    cached = 0;
    Value bottom, compass, bar;
    if (!root.GetMember("BottomCenterGroup_mc", &bottom) || !bottom.GetMember("CompassWidget_mc", &compass) ||
        !compass.GetMember("CompassBar_mc", &bar)) return 0;
    compass.SetMember("B21Compass", Value{true});
    bar.SetMember("B21CompassBar", Value{true});
    for (auto& object : menu.hudObjects) {
        auto* target = reinterpret_cast<RE::BSGFxShaderFXTarget*>(object.get());
        Value mark;
        if (!target || !target->IsObject() || !target->GetMember("B21Compass", &mark) || !mark.IsBoolean()) continue;
        const auto* base = reinterpret_cast<const std::byte*>(object.get());
        auto* ownBar = reinterpret_cast<Value*>(const_cast<std::byte*>(base + 0x100));
        if (!ownBar->IsObject() || !ownBar->GetMember("B21CompassBar", &mark) || !mark.IsBoolean()) break;
        const float radius = *reinterpret_cast<const float*>(base + 0x560);
        if (std::isfinite(radius) && radius > 0 && radius < 10000) cached = radius;
        break;
    }
    static double logged{};
    if (std::exchange(logged, cached) != cached) spdlog::info("status HUD: engine compass radius {}", cached);
    return cached;
}

// HUDActiveEffectsDisplay's icon sets, a bit per IconFrame: HUD colour, yellow, orange and red at +0x100, whether they are
// set at +0x120 and their lock at +0x130 (OG 1.10.163, NG 1.10.984, AE 1.11.221 and 1.11.240). The clip itself keeps only
// the frame, not the colour. Found by its vtable on every call: a save load can put a smaller component at the address of
// the last one, where +0x130 is no lock and waiting for it hung the loading screen. 0 when not found.
std::uint64_t RedEffects(const RE::HUDMenu& menu)
{
    static const REL::Relocation<std::uintptr_t> vtable{RE::VTABLE::HUDActiveEffectsDisplay[0]};
    for (const auto& object : menu.hudObjects) {
        auto* base = reinterpret_cast<std::byte*>(object.get());
        if (!base || *reinterpret_cast<const std::uintptr_t*>(base) != vtable.address()) continue;
        const RE::BSAutoLock lock{*reinterpret_cast<RE::BSSpinLock*>(base + 0x130)};
        return *reinterpret_cast<const bool*>(base + 0x120) ? reinterpret_cast<const std::uint64_t*>(base + 0x100)[3] : 0;
    }
    return 0;
}

// FO4's look: the HUD-colour tint and, where the clip had them, the shaded box and its brackets. Off plays the movie
// in its own colours: the colour quad stays on, in white, since FO4's HUD glass pass (ImageSpaceEffectHUDGlass::
// UpdateGeometry) composites the HUD only inside the components' colour quads, and a clip without one never shows.
// Reapplied each frame, as the engine's colour event puts the HUD colour back.
void ApplyVaultBoyLook(Value& clip, RE::BSGFxShaderFXTarget* target, notices::VaultBoyLook look)
{
    using Flags = RE::UIShaderColors::Flags;
    const bool boxed = look.boxed && Boolean(clip, "B21Boxed");
    if (Boolean(clip, "bShowBrackets") != boxed) clip.SetMember("bShowBrackets", Value{boxed});
    if (!target) return;
    auto& states = target->shaderFX.enabledStates;
    if (boxed && Boolean(clip, "B21Shaded")) states.set(Flags::kBackgroundQuad);
    else states.reset(Flags::kBackgroundQuad);
    if (look.tinted && !look.ink) return target->CreateAndSetFiltersToHUD(RE::HUDColorTypes::kGameplayHUDColor);
    // The engine's tint is the clip's colour transform (EnableColorMultipliers writes it, keeping the alpha, the stock
    // fade); shaderFX.colorMultipliers only caches it, so setting those alone left the movie white.
    const auto channel = [&](int shift) { return look.ink ? static_cast<float>((look.ink >> shift) & 0xFF) / 255.0F : 1.0F; };
    target->CreateAndSetFiltersToColor(RE::NiColor{channel(IM_COL32_R_SHIFT), channel(IM_COL32_G_SHIFT), channel(IM_COL32_B_SHIFT)}, 1.0F);
}

// [Status] bStockWidgets: the crippled-limb Vault Boy stays FO4's movie, tinted in the style's ink by the engine's own
// colour multiplier, as the workbench perk cards are. A custom colour is one the HUD colour updates leave alone, so it is
// set again only when the ink, the component or its colour type changed.
void TintConditionBoy(RE::HUDMenu& menu, Value& root, ImU32 ink)
{
    static RE::BSGFxShaderFXTarget* tinted{};
    static ImU32 applied{};
    Value group, clip;
    if (!root.GetMember("TopRightGroup_mc", &group) || !group.GetMember("VaultBoyCondition_mc", &clip) || !clip.IsDisplayObject()) return;
    auto* target = VaultBoyTarget(menu, clip, kConditionBoy);
    if (!target) return;
    const bool custom = target->HUDColorType == RE::HUDColorTypes::kCustomColor;
    if (ink && (target != tinted || ink != applied || !custom)) {
        const auto channel = [&](int shift) { return static_cast<float>((ink >> shift) & 0xFF) / 255.0F; };
        target->CreateAndSetFiltersToColor(RE::NiColor{channel(IM_COL32_R_SHIFT), channel(IM_COL32_G_SHIFT), channel(IM_COL32_B_SHIFT)}, 1.0F);
        tinted = target;
        applied = ink;
    } else if (!ink && target == tinted) {
        if (custom) target->CreateAndSetFiltersToHUD(RE::HUDColorTypes::kGameplayHUDColor);
        tinted = nullptr;
    }
}

// The engine draws a component's shaded box over the widget itself, so leasing only its children left an empty box up.
void HideStockBox(RE::HUDMenu& menu, Value& root, const char* groupName, const char* name, std::size_t slot, bool hide)
{
    using Flags = RE::UIShaderColors::Flags;
    Value group, clip, shaded;
    if (!root.GetMember(groupName, &group) || !group.GetMember(name, &clip) || !clip.IsDisplayObject()) return;
    auto* target = VaultBoyTarget(menu, clip, slot);
    if (!target) return;
    auto& states = target->shaderFX.enabledStates;
    if (!clip.GetMember("B21Shaded", &shaded) || !shaded.IsBoolean()) {
        shaded = Value{states.all(Flags::kBackgroundQuad)};
        clip.SetMember("B21Shaded", shaded);
    }
    if (hide) states.reset(Flags::kBackgroundQuad);
    else if (shaded.GetBoolean()) states.set(Flags::kBackgroundQuad);
}

void HideStockBoxes(RE::HUDMenu& menu, Value& root, bool grenade, bool tutorial)
{
    HideStockBox(menu, root, "RightMeters_mc", "ExplosiveAmmoCount_mc", kGrenadeBox, grenade);
    HideStockBox(menu, root, "HUDNotificationsGroup_mc", "TutorialText_mc", kTutorialBox, tutorial);
}

// A level-up plays FO4's own animated thumbs-up (the loaders' default movie, DefaultBoy.swf) in the perk clip, and
// unloads it after. The perk clip's engine side only unloads the perk movie it loaded itself.
void PlayLevelUpMovie(Value& root, bool play)
{
    Value clip;
    if (!VaultBoyClip(root, 1, clip) || Boolean(clip, "B21LevelUp") == play) return;
    clip.SetMember("B21LevelUp", Value{play});
    const Value url{""};
    if (play) clip.Invoke("SWFLoad", nullptr, &url, 1);
    else clip.Invoke("SWFUnload");
}

void LogVaultBoy(std::size_t index, Value& clip, const std::optional<notices::ClipPlace>& place,
                 const std::optional<overlay::VaultBoyBox>& slot, const Scaleform::Render::Rect<float>& visible)
{
    static std::array<std::string, kVaultBoyClips.size()> last;
    // Sampled: one line costs over a hundred Scaleform reads (the whole parent chain).
    static std::array<Clock::time_point, kVaultBoyClips.size()> due{};
    if (const auto now = Clock::now(); now < due[index]) return;
    else due[index] = now + std::chrono::milliseconds(500);
    Value image, movie, url;
    std::string swf = "-";
    int children = 0;
    bool imageVisible = false;
    if (clip.GetMember("VaultBoyImageInternal_mc", &image) && image.IsDisplayObject()) {
        imageVisible = Boolean(image, "visible");
        children = static_cast<int>(Number(image, "numChildren"));
        const Value first{0};
        if (children > 0 && image.Invoke("getChildAt", &movie, &first, 1) && movie.GetMember("SwfLoaderURL", &url) && url.IsString())
            swf = url.GetString();
    }
    const double alpha = Number(clip, "alpha");
    auto line = std::format("{} swf={} children={} imageVisible={} alpha={} visible={} x={:.0f} y={:.0f} scale={:.2f}",
                            kVaultBoyClips[index].second, swf, children, imageVisible, alpha <= 0 ? "off" : alpha >= 1 ? "on" : "fading",
                            Boolean(clip, "visible"),
                            Number(clip, "x"), Number(clip, "y"), Number(clip, "scaleX"));
    if (place && slot)
        line += std::format(" slot=[{:.0f} {:.0f} {:.0f} {:.0f}] on {:.0f}x{:.0f} shown={} frame=[{:.0f} {:.0f} {:.0f} {:.0f}]", slot->box[0],
                            slot->box[1], slot->box[2], slot->box[3], slot->screenW, slot->screenH, slot->shown, visible.x1, visible.y1,
                            visible.x2, visible.y2);
    Value stage, bounds;
    if (clip.GetMember("stage", &stage) && stage.IsDisplayObject() && clip.Invoke("getBounds", &bounds, &stage, 1) && bounds.IsObject())
        line += std::format(" stageBounds=[{:.0f} {:.0f} {:.0f} {:.0f}]", Number(bounds, "x"), Number(bounds, "y"), Number(bounds, "width"),
                            Number(bounds, "height"));
    for (Value node = clip, parent; node.IsDisplayObject(); node = parent) {
        Value name, transform, color, mask, scroll;
        const bool named = node.GetMember("name", &name) && name.IsString();
        line += std::format(" | {} vis={} a={:.2f}", named ? name.GetString() : "?", Boolean(node, "visible"), Number(node, "alpha"));
        if (node.GetMember("transform", &transform) && transform.GetMember("colorTransform", &color) && color.IsObject())
            line += std::format(" cx=({:.2f} {:.2f} {:.2f} {:.2f}|{:.0f} {:.0f} {:.0f} {:.0f})", Number(color, "redMultiplier"),
                                Number(color, "greenMultiplier"), Number(color, "blueMultiplier"), Number(color, "alphaMultiplier"),
                                Number(color, "redOffset"), Number(color, "greenOffset"), Number(color, "blueOffset"), Number(color, "alphaOffset"));
        if (node.GetMember("mask", &mask) && mask.IsDisplayObject()) line += " mask";
        if (node.GetMember("scrollRect", &scroll) && scroll.IsObject()) line += " scrollRect";
        if (!node.GetMember("parent", &parent)) break;
    }
    if (std::exchange(last[index], line) != line) spdlog::info("status HUD: Vault Boy {}", line);
}

// The loader stores the url on the movie; empty for its DefaultBoy.swf.
std::string VaultBoyMovieUrl(Value& clip)
{
    Value image, movie, url;
    const Value first{0};
    if (clip.GetMember("VaultBoyImageInternal_mc", &image) && image.IsDisplayObject() && Number(image, "numChildren") > 0 &&
        image.Invoke("getChildAt", &movie, &first, 1) && movie.GetMember("SwfLoaderURL", &url) && url.IsString())
        return url.GetString();
    return {};
}

// A movie the converted SeventySix.esm ships: full colour art that a tint would flatten. Its quest movies share FO4's
// own folders, so only the archive's name table tells them apart; every other movie, a mod's included, is white line
// art drawn for the tint.
bool Fo76VaultBoy(const std::string& url)
{
    if (url.empty()) return false;
    static const auto converted = [] {
        std::ifstream ba2(std::filesystem::current_path() / "Data" / "SeventySix - Main.ba2", std::ios::binary);
        return fusionhud::core::Ba2InterfacePaths(ba2);
    }();
    return converted.contains(fusionhud::core::InterfacePath(url));
}

void PlaceVaultBoys(RE::HUDMenu& menu, Movie& movie, Value& root, const std::optional<overlay::VaultBoyBox>& vaultBoy,
                    const std::optional<overlay::VaultBoyBox>& levelUp = std::nullopt)
{
    const auto visible = movie.GetVisibleFrameRect();
    for (std::size_t i = 0; i < kVaultBoyClips.size(); ++i) {
        Value clip, parent, transform, matrix;
        if (!VaultBoyClip(root, i, clip)) continue;
        const auto look = notices::VaultBoyLookFor(style::Family(), !Fo76VaultBoy(VaultBoyMovieUrl(clip)),
                                                  style::Scheme(style::Family()) == fusionui::fo76::theme::ColorScheme::Fo76);
        const bool leveling = i == 1 && levelUp;
        const auto& slot = leveling ? levelUp : vaultBoy;
        const bool moved = Boolean(clip, "B21Moved");
        std::optional<notices::ClipPlace> place;
        if (slot && clip.GetMember("parent", &parent) && parent.GetMember("transform", &transform) &&
            transform.GetMember("concatenatedMatrix", &matrix) && matrix.IsObject()) {
            Value alignment;
            const bool centered = clip.GetMember("ClipAlignment", &alignment) && alignment.IsString() &&
                                  std::string_view{alignment.GetString()} == "Center";
            place = notices::PlaceVaultBoy(slot->box, {visible.x1, visible.y1, visible.x2, visible.y2}, slot->screenW,
                                           slot->screenH, {Number(matrix, "a"), Number(matrix, "d"), Number(matrix, "tx"), Number(matrix, "ty")},
                                           Number(clip, "maxClipHeight"),
                                           Number(clip, "questAnimStageWidth", 550) / Number(clip, "questAnimStageHeight", 400), centered);
        }
        if (place) {
            if (!moved) {
                for (const auto& [key, saved] : kVaultBoySaved) clip.SetMember(saved, Value{Number(clip, key)});
                clip.SetMember("B21Moved", Value{true});
                clip.SetMember("B21Boxed", Value{Boolean(clip, "bShowBrackets")});
                const auto* target = VaultBoyTarget(menu, clip, i);
                clip.SetMember("B21Shaded", Value{target && target->shaderFX.enabledStates.all(RE::UIShaderColors::Flags::kBackgroundQuad)});
            }
            clip.SetMember("x", Value{place->x});
            clip.SetMember("y", Value{place->y});
            clip.SetMember("scaleX", Value{place->scaleX});
            clip.SetMember("scaleY", Value{place->scaleY});
            ApplyVaultBoyLook(clip, VaultBoyTarget(menu, clip, i), look);
            // The perk widget is faded out; it fades from what it reads back, so this fades the movie out after.
            if (leveling) {
                clip.SetMember("alpha", Value{1.0});
                clip.SetMember("visible", Value{true});
            }
        } else if (moved) {
            for (const auto& [key, saved] : kVaultBoySaved) clip.SetMember(key, Value{Number(clip, saved)});
            ApplyVaultBoyLook(clip, VaultBoyTarget(menu, clip, i), {true, true});
            clip.SetMember("B21Moved", Value{false});
        }
        LogVaultBoy(i, clip, place, slot, visible);
    }
}

RE::NiPointer<RE::Actor> HealthTarget()
{
    static REL::Relocation<const ids::HudDataModelState**> model{ids::HUDDataModelSingleton};
    const auto* data = *model;
    if (!data) return nullptr;
    const auto raw = data->health.DisplayedHandle();
    RE::ObjectRefHandle handle;
    static_assert(sizeof(handle) == sizeof(raw));
    std::memcpy(std::addressof(handle), std::addressof(raw), sizeof(handle));
    const auto reference = raw ? handle.get() : nullptr;
    return reference ? RE::NiPointer<RE::Actor>{reference->As<RE::Actor>()} : nullptr;
}

bool RefreshCombatMeters(RE::PlayerCharacter* player, std::uint64_t token)
{
    CombatMeters next;
    bool hostileTarget = false;
    if (player && healthEnabled) {
        const auto* values = RE::ActorValue::GetSingleton();
        const auto addEncounter = [&](RE::Actor* actor, bool boss) {
            if (!actor || actor == player || !boss || !values || !values->health || next.encounters.size() >= 3 || actor->IsDead(false) ||
                std::any_of(next.encounters.begin(), next.encounters.end(), [&](const auto& row) { return row.id == actor->formID; })) return;
            const auto current = actor->GetActorValue(*values->health);
            const auto maximum = current - actor->GetModifier(RE::ACTOR_VALUE_MODIFIER::kDamage, *values->health);
            if (maximum > 0 && std::isfinite(current) && std::isfinite(maximum))
                next.encounters.push_back({actor->formID, actor->GetDisplayFullName(), std::clamp(current / maximum, 0.0F, 1.0F)});
        };
        for (auto& bar : pull::Encounters()) {
            hostileTarget |= bar.hostileTarget;
            if (next.encounters.size() < 3) next.encounters.push_back({bar.id, std::move(bar.name), std::clamp(bar.health, 0.0F, 1.0F)});
        }
        const auto vehicle = [](const FUSIONHUD_Actor& info) {
            return info.set & FUSIONHUD_ACTOR_VEHICLE && std::isfinite(info.vehicleHealth) ? std::clamp(info.vehicleHealth, 0.0F, 1.0F) : -1.0F;
        };
        next.playerVehicle = vehicle(pull::Actor(player));
        if (const auto target = HealthTarget()) {
            const auto info = pull::Actor(target.get());
            next.enemyVehicle = vehicle(info);
            next.enemyId = target->formID;
            next.enemyLevel = target->GetLevel();
            next.enemyHostile = target->GetHostileToActor(player);
            next.enemyRank = info.stars;
            next.enemyBoss = info.boss != 0;
            next.enemyWorld = nameplates::HeadAnchor(*target);
            addEncounter(target.get(), next.enemyBoss);
        }
        std::size_t visited{};
        for (const auto& handle : player->actorsToDisplayOnTheHUD) {
            if (++visited > 32 || next.encounters.size() >= 3) break;
            const auto actor = handle.get();
            if (actor && actor->IsInCombat() && actor->GetHostileToActor(player)) addEncounter(actor.get(), pull::Actor(actor.get()).boss != 0);
        }
    }
    std::scoped_lock lock(combatMutex);
    if (token != epoch || !loaded) return false;
    combatMeters = std::move(next);
    return hostileTarget;
}

const RE::BSScript::Variable* ScriptVariable(const RE::BSScript::Object& object, const char* name)
{
    for (auto* type = object.GetTypeInfo(); type && type->Valid(); type = type->GetParent()) {
        const auto* variables = type->GetVariableIter();
        const auto* parent = type->GetParent();
        const auto offset = parent ? parent->GetVariableCount() : 0;
        for (std::uint32_t i = 0; i < type->GetNumVariables(); ++i)
            if (variables[i].name == name) return &object.variables[offset + i];
    }
    return nullptr;
}

float NeedFraction(const RE::BSScript::Variable* pool, const RE::BSScript::Variable* minimum)
{
    if (!pool || !minimum || !pool->is<std::int32_t>() || !minimum->is<std::int32_t>() ||
        RE::BSScript::get<std::int32_t>(*minimum) >= 0) return -1;
    return std::clamp(1.0F - static_cast<float>(RE::BSScript::get<std::int32_t>(*pool)) /
        static_cast<float>(RE::BSScript::get<std::int32_t>(*minimum)), 0.0F, 1.0F);
}

RE::BSTSmartPointer<RE::BSScript::Object> QuestScript(RE::BSScript::IVirtualMachine& vm, RE::TESQuest* quest, const char* script)
{
    RE::BSTSmartPointer<RE::BSScript::Object> object;
    if (!quest) return object;
    auto& handles = vm.GetObjectHandlePolicy();
    const auto handle = handles.GetHandleForObject(RE::BSScript::GetVMTypeID<RE::TESQuest>(), quest);
    if (handle == handles.EmptyHandle() || !vm.FindBoundObject(handle, script, false, object, false) || !object ||
        !object->IsInitialized()) return {};
    return object;
}

float PropertyFill(const RE::BSScript::Object& object, const char* value, const char* full)
{
    const auto* meter = object.GetProperty(value);
    const auto* top = object.GetProperty(full);
    return meter && top && meter->is<float>() && top->is<float>()
               ? hudrules::NeedFill(RE::BSScript::get<float>(*meter), 0, RE::BSScript::get<float>(*top))
               : -1.0F;
}

// Needs mods outside Survival keep their meters where no other source reaches. Hunger and Hydration: only HH_Core's
// properties (0..MaxMeter), drawn through its own HUDFramework widget. Advanced Needs 76: hunger, thirst and sleep
// stages (0 fine .. 3) in globals while Flashy_NeedsMain runs (it stops itself in Survival), shown only as messages
// and effects.
void ReadModNeeds(RE::BSScript::IVirtualMachine* vm)
{
    using fusionframework::forms::LookupForm;
    if (const auto hh = vm ? QuestScript(*vm, LookupForm<RE::TESQuest>(0xF99, "HungerAndHydration.esp"), "HH_Core")
                           : RE::BSTSmartPointer<RE::BSScript::Object>{}) {
        hunger = PropertyFill(*hh, "Food", "MaxMeter");
        thirst = PropertyFill(*hh, "Water", "MaxMeter");
        return;
    }
    constexpr std::string_view an76 = "Flashy_PersonalEssentials.esp";
    const auto* needs = LookupForm<RE::TESQuest>(0x1EDD, an76);
    if (!needs || !(needs->data.flags & std::to_underlying(RE::QuestFlag::kEnabled))) return;
    const auto stage = [&](RE::TESFormID id) {
        const auto* global = LookupForm<RE::TESGlobal>(id, an76);
        return global ? hudrules::NeedFill(global->value, 3, 0) : -1.0F;
    };
    hunger = stage(0x1F09);
    thirst = stage(0x1F0B);
    // Flashy_Needs_BlockSleep: the player switched the sleep need off in AN76's MCM.
    if (const auto* blocked = LookupForm<RE::TESGlobal>(0x1B499, an76); blocked && blocked->value > 0) return;
    if (const auto* sleep = LookupForm<RE::TESGlobal>(0x1F0A, an76)) sleepLevel = hudrules::StagedSleepLevel(sleep->value, 3);
}

// Advanced Needs 76's hygiene chores, each switched on in its MCM and due on the game day its actor value holds.
float An76Hygiene(RE::PlayerCharacter* player)
{
    using fusionframework::forms::LookupForm;
    constexpr std::string_view an76 = "Flashy_PersonalEssentials.esp";
    const auto* calendar = RE::Calendar::GetSingleton();
    if (!player || !calendar || !calendar->gameDaysPassed) return -1;
    const auto due = [&](RE::TESFormID chore, RE::TESFormID day) -> std::optional<float> {
        const auto* on = LookupForm<RE::TESGlobal>(chore, an76);
        const auto* value = LookupForm<RE::ActorValueInfo>(day, an76);
        if (!on || on->value != 1 || !value) return std::nullopt;
        return player->GetActorValue(*value);
    };
    // Flashy_NeedsHygieneBathing with Flashy_Hygiene_NextBath, Flashy_NeedsHygieneDental with Flashy_Hygiene_NextDental.
    return hudrules::An76HygieneFill(calendar->gameDaysPassed->value, due(0x33032, 0x33038), due(0x33031, 0x33029));
}

// Nuclear Winter's readings while Winter_GameplayToggle has its systems on: Winter_CoreTemp, Winter_AmbientTemp (the air
// the player feels, interiors and heat included, as its own widget shows it) and Winter_WindSpeed, in °F and mph. Its
// unit choices: Winter_TemperatureScale and Winter_WindScale, 1 for °C and km/h.
struct NuclearWinter {
    float body = NAN, ambient = NAN, wind = NAN;
    bool celsius{}, kmh{};
};
NuclearWinter ReadNuclearWinter()
{
    constexpr std::string_view plugin = "Nuclear Winter.esp";
    const auto value = [&](RE::TESFormID id) {
        const auto* global = fusionframework::forms::LookupForm<RE::TESGlobal>(id, plugin);
        return global ? global->value : NAN;
    };
    NuclearWinter read{.celsius = value(0x2684) == 1, .kmh = value(0xC834) == 1};
    if (value(0x89A5) == 1) read.body = value(0x2685), read.ambient = value(0xF99), read.wind = value(0x2E20);
    return read;
}

float ScriptFill(float fill)
{
    return std::isfinite(fill) && fill >= 0 ? std::min(fill, 1.0F) : -1.0F;
}

void SetHygiene(std::monostate, float fill)
{
    scriptHygiene = ScriptFill(fill);
}

void SetTemperature(std::monostate, float fahrenheit)
{
    scriptBodyTemperature = fusionhud::readouts::TemperatureShown(fahrenheit) ? fahrenheit : NAN;
}

void SetAmbientTemperature(std::monostate, float fahrenheit)
{
    scriptAmbientTemperature = fusionhud::readouts::TemperatureShown(fahrenheit) ? fahrenheit : NAN;
}

void SetWindSpeed(std::monostate, float mph)
{
    scriptWindSpeed = fusionhud::readouts::WindShown(mph) ? mph : NAN;
}

bool BindNeedsScript(RE::BSScript::IVirtualMachine* vm)
{
    vm->BindNativeMethod("FusionHUD:Needs", "SetHygiene", SetHygiene);
    vm->BindNativeMethod("FusionHUD:Needs", "SetTemperature", SetTemperature);
    vm->BindNativeMethod("FusionHUD:Needs", "SetAmbientTemperature", SetAmbientTemperature);
    vm->BindNativeMethod("FusionHUD:Needs", "SetWindSpeed", SetWindSpeed);
    return true;
}

std::vector<fusionui::screens::hud::Readout> NeedReadouts()
{
    namespace readouts = fusionhud::readouts;
    std::vector<fusionui::screens::hud::Readout> rows;
    const bool celsius = readoutCelsius;
    if (const float f = bodyTemperature; readouts::TemperatureShown(f)) rows.push_back({"hud.temperature", readouts::Temperature(f, celsius, true)});
    if (const float f = ambientTemperature; readouts::TemperatureShown(f)) rows.push_back({"hud.temperature.ambient", readouts::Temperature(f, celsius, false)});
    if (const float mph = windSpeed; readouts::WindShown(mph)) {
        const bool kmh = readoutKmh;
        rows.push_back({"hud.wind", readouts::Wind(mph, kmh, kmh ? fusionhud::i18n::Text("$FusionHUD_UnitKmh", "km/h") : fusionhud::i18n::Text("$FusionHUD_UnitMph", "mph"))});
    }
    return rows;
}

// In Survival or with a needs mod, unless [Status] bCarryWeightAlways; nullopt while unknown. A provider's hunger and
// thirst (Tales') do not count: they show in every difficulty.
std::optional<fusionui::screens::hud::CarryWeight> CarryWeightShown()
{
    // Without the status meters no frame is built, so [ContextualHUD] sCarryWeight could not hide it.
    if (!healthEnabled || (!needsActive && !carryWeightOutsideSurvival)) return std::nullopt;
    const float carried = carryWeight, maximum = maxCarryWeight;
    if (!std::isfinite(carried) || !(maximum > 0) || carried < 0) return std::nullopt;
    return fusionui::screens::hud::CarryWeight{carried, maximum, carryWeightNear};
}

// HC_ManagerScript keeps the sleep level (HC_SE_* values) on the player as an actor value. A needs mod can keep it, and
// the rule, up to date in every difficulty.
void ReadSleepLevel(RE::PlayerCharacter* player)
{
    const auto* sleepRule = fusionframework::forms::LookupForm<RE::TESGlobal>(0x812, "Fallout4.esm");  // HC_Rule_SleepEffects
    const auto* sleepEffect = fusionframework::forms::LookupForm<RE::ActorValueInfo>(0x828, "Fallout4.esm");  // HC_SleepEffect
    if (sleepRule && sleepRule->value > 0 && sleepEffect && player)
        if (const auto level = player->GetActorValue(*sleepEffect); std::isfinite(level)) sleepLevel = std::max(0, static_cast<int>(level));
}

void RefreshNeeds(const FUSIONHUD_Status& status)
{
    hunger = thirst = hygiene = -1;
    bodyTemperature = ambientTemperature = windSpeed = NAN;
    sleepLevel = -1;
    needsActive = false;
    if (status.set & FUSIONHUD_STATUS_NO_NEEDS && status.noNeeds) return;
    const bool providerNeeds = status.set & (FUSIONHUD_STATUS_HUNGER | FUSIONHUD_STATUS_THIRST);
    auto* player = RE::PlayerCharacter::GetSingleton();
    // Survival has no hygiene or temperature, so a mod's meters and readouts show in every difficulty. Each takes a
    // provider's value, else a script's, else Fusion HUD's own reading of the mod.
    using fusionhud::readouts::Shown;
    const bool hudFramework = fusionframework::forms::LoadedFile("HUDFramework.esm");
    if (Shown(showHygiene, hudFramework))
        hygiene = status.set & FUSIONHUD_STATUS_HYGIENE ? status.hygiene
                  : scriptHygiene >= 0                 ? scriptHygiene.load()
                                                       : An76Hygiene(player);
    const auto winter = ReadNuclearWinter();
    const auto pick = [&](uint32_t bit, float provided, float script, float own) {
        return status.set & bit ? provided : !std::isnan(script) ? script : own;
    };
    if (Shown(showBodyTemperature, hudFramework))
        bodyTemperature = pick(FUSIONHUD_STATUS_TEMPERATURE, status.temperature, scriptBodyTemperature, winter.body);
    if (Shown(showAmbientTemperature, hudFramework))
        ambientTemperature = pick(FUSIONHUD_STATUS_AMBIENT_TEMPERATURE, status.ambientTemperature, scriptAmbientTemperature, winter.ambient);
    if (Shown(showWindSpeed, hudFramework))
        windSpeed = pick(FUSIONHUD_STATUS_WIND_SPEED, status.windSpeed, scriptWindSpeed, winter.wind);
    readoutCelsius = readoutUnits == 0 ? winter.celsius : readoutUnits == 2;
    readoutKmh = readoutUnits == 0 ? winter.kmh : readoutUnits == 2;
    const bool survival = player && player->GetDifficultyLevel() >= RE::DifficultyLevel::kSurvival;
    auto* game = RE::GameVM::GetSingleton();
    const auto vm = game ? game->GetVM() : nullptr;
    needsActive = survival;
    if (!hudrules::NeedsActive(survival, providerNeeds)) {
        ReadModNeeds(vm.get());
        needsActive = hunger >= 0 || thirst >= 0;
        return;
    }
    if (providerNeeds) {
        if (status.set & FUSIONHUD_STATUS_HUNGER) hunger = status.hunger;
        if (status.set & FUSIONHUD_STATUS_THIRST) thirst = status.thirst;
        ReadSleepLevel(player);
        return;
    }
    auto* quest = fusionframework::forms::LookupForm<RE::TESQuest>(0x80E, "Fallout4.esm");
    auto* rule = fusionframework::forms::LookupForm<RE::TESGlobal>(0x854, "Fallout4.esm");
    if (!quest || !rule || rule->value <= 0 || !vm) return;
    const auto object = QuestScript(*vm, quest, "Hardcore:HC_ManagerScript");
    if (!object) return;
    const auto* active = ScriptVariable(*object, "bHardcoreIsRunning");
    if (!active || !active->is<bool>() || !RE::BSScript::get<bool>(*active)) return;
    hunger = NeedFraction(ScriptVariable(*object, "FoodPool"), object->GetProperty("iFoodPoolStarvingAmount"));
    thirst = NeedFraction(ScriptVariable(*object, "DrinkPool"), object->GetProperty("iDrinkPoolSeverelyDehydratedAmount"));
    ReadSleepLevel(player);
}

// FO4 hid its HP meter at full health and left its Percent at 0 (the native bar drew empty), so
// read the actor values the stock meters come from. Rads take max HP away 1:1000, as in FO4.
void RefreshMeters(RE::PlayerCharacter* player)
{
    const auto* values = RE::ActorValue::GetSingleton();
    float hp = -1, rads = -1, ap = -1, fatigue = 0, healing = 0;
    bool healthFull = true, actionPointsFull = true;
    if (player && values && values->health && values->rads && values->actionPoints) {
        const auto maximum = [&](const RE::ActorValueInfo& value) {
            return player->GetPermanentActorValue(value) + player->GetModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, value);
        };
        const auto fraction = [&](const RE::ActorValueInfo& value) {
            const auto current = player->GetActorValue(value);
            return maximum(value) > 0 && std::isfinite(current) ? std::clamp(current / maximum(value), 0.0F, 1.0F) : -1.0F;
        };
        hp = fraction(*values->health);
        if (hp > 0) healing = heal::Pending(*player) / maximum(*values->health);
        ap = fraction(*values->actionPoints);
        // Fatigue caps AP at FatigueAPMax (AiFormulas::AVDeriveFatigueAPMax), which is the full AP without it.
        if (values->fatigueAPMax && maximum(*values->actionPoints) > 0)
            if (const auto cap = player->GetActorValue(*values->fatigueAPMax); std::isfinite(cap))
                fatigue = std::clamp(1 - cap / maximum(*values->actionPoints), 0.0F, 1.0F);
        const auto radiation = player->GetActorValue(*values->rads);
        if (std::isfinite(radiation)) rads = std::clamp(radiation / 1000.0F, 0.0F, 1.0F);
        healthFull = contextual::MeterFull(player->GetActorValue(*values->health), maximum(*values->health), std::max(rads, 0.0F));
        actionPointsFull = contextual::MeterFull(player->GetActorValue(*values->actionPoints), maximum(*values->actionPoints));
    }
    hpFull = healthFull;
    apFull = actionPointsFull;
    hpPercent = hp;
    healingPercent = healing;
    radsPercent = rads;
    fatiguePercent = fatigue;
    apPercent = ap;
}

void RefreshFusionCore(RE::PlayerCharacter* player)
{
    const auto* values = RE::ActorValue::GetSingleton();
    // As UpdatePowerArmorHUD feeds the helmet's core dial and its spare-core counter.
    float charge = -1;
    int cores = 0;
    if (player && values && values->powerArmorBattery && RE::PowerArmor::PlayerInPowerArmor()) {
        auto* settings = RE::GameSettingCollection::GetSingleton();
        const auto* capacity = settings ? settings->GetSetting("fNewBatteryCapacity") : nullptr;
        charge = fusionhud::fusioncore::Charge(player->GetActorValue(*values->powerArmorBattery), capacity ? capacity->GetFloat() : 0.0F);
        if (auto* battery = RE::PowerArmor::GetDefaultBatteryObject()) cores = static_cast<int>(player->GetInventoryObjectCount(battery));
    }
    coreCharge = charge;
    coreCount = cores;
}

// Quest names carry the same <Alias=...> tags as objectives; FO4's HUDNotificationEvent resolves them this way too.
std::string QuestTitle(const RE::TESQuest& quest, std::uint32_t instance)
{
    RE::BSString resolved;
    resolved.Set(quest.fullName.QString(), 0);
    RE::BGSQuestInstanceText::ParseString(&resolved, &quest, instance);
    return itemsorter::Of(nullptr, resolved.c_str()).name;
}

std::string ObjectiveText(const RE::BGSQuestObjective& objective, std::uint32_t instance)
{
    RE::BSString resolved;
    resolved.Set(objective.displayText.QString(), 0);
    RE::BGSQuestInstanceText::ParseString(&resolved, objective.ownerQuest, instance);
    return resolved.c_str();
}

questtracker::State QuestOutcome(const RE::TESQuest& quest)
{
    if (quest.data.flags & static_cast<std::uint16_t>(RE::QuestFlag::kFailed)) return questtracker::State::kFailed;
    if (quest.data.flags & static_cast<std::uint16_t>(RE::QuestFlag::kCompleted)) return questtracker::State::kComplete;
    return questtracker::State::kInProgress;
}

std::optional<questtracker::State> ObjectiveState(RE::QUEST_OBJECTIVE_STATE state)
{
    switch (state) {
    case RE::QUEST_OBJECTIVE_STATE::kDisplayed: return questtracker::State::kInProgress;
    case RE::QUEST_OBJECTIVE_STATE::kCompleted:
    case RE::QUEST_OBJECTIVE_STATE::kCompletedDisplayed: return questtracker::State::kComplete;
    case RE::QUEST_OBJECTIVE_STATE::kFailed:
    case RE::QUEST_OBJECTIVE_STATE::kFailedDisplayed: return questtracker::State::kFailed;
    default: return std::nullopt;
    }
}

// Display types from a provider's category (0 main, 1 side, 2 misc, 3 event), else the quest's Pip-Boy DATA tab.
questtracker::DisplayType DisplayType(const RE::TESQuest& quest, const FUSIONHUD_Quest& info)
{
    const int category = info.set & FUSIONHUD_QUEST_CATEGORY ? info.category : static_cast<int>(pipboy::core::ClassifyFo4QuestType(quest.data.questType));
    switch (category) {
    case 0: return questtracker::DisplayType::kMain;
    case 1: return questtracker::DisplayType::kSide;
    case 3: return questtracker::DisplayType::kEvent;
    default: return questtracker::DisplayType::kMisc;
    }
}

void RefreshPresentation(RE::PlayerCharacter* player, const FUSIONHUD_Status& status)
{
    feral = status.set & FUSIONHUD_STATUS_FERAL ? status.feral : -1.0F;
    glow = status.set & FUSIONHUD_STATUS_GLOW ? status.glow : 0.0F;
    insideArea = (status.set & FUSIONHUD_STATUS_INSIDE_AREA) && status.insideArea;
    // Copied out under the quest target spin lock; the text parsing and provider calls below run after it.
    struct Listed {
        const RE::BGSQuestObjective* objective;
        RE::TESQuest* quest;
        std::uint32_t instance;
        questtracker::State state;
        std::vector<questtracker::TargetHandles> targets;
    };
    std::vector<Listed> listed;
    if (player) {
        RE::BSAutoLock<RE::BSSpinLock> lock(player->questTargetLock);
        for (const auto& item : player->objectives) {
            const auto* objective = item.objective;
            auto* quest = objective ? objective->ownerQuest : nullptr;
            const auto state = ObjectiveState(item.enstanceState.get());
            if (!quest || !quest->GetActive() || item.instanceID != quest->currentInstanceID || !state ||
                objective->displayText.QEmpty()) continue;
            auto& row = listed.emplace_back(objective, quest, item.instanceID, *state);
            if (!(quest->data.flags & 1) || item.enstanceState.get() != RE::QUEST_OBJECTIVE_STATE::kDisplayed ||
                QuestOutcome(*quest) != questtracker::State::kInProgress || !objective->targets) continue;
            const auto active = player->questTargets.find(quest);
            for (std::uint32_t i = 0; active != player->questTargets.end() && active->second && i < objective->numTargets; ++i) {
                const auto* target = objective->targets[i];
                if (!target || std::find(active->second->begin(), active->second->end(), target) == active->second->end()) continue;
                for (const auto* member : target->target) if (member) {
                    questtracker::TargetHandles handles;
                    std::memcpy(&handles.reference, &member->reference, sizeof(handles.reference));
                    handles.compass = handles.reference;
                    if (const auto& doors = member->teleportPath.doors; !doors.empty() && doors[0].door) {
                        const auto door = doors[0].door->GetHandle();
                        std::memcpy(&handles.compass, &door, sizeof(handles.compass));
                    }
                    row.targets.push_back(handles);
                }
            }
        }
    }
    std::vector<questtracker::Quest> live;
    std::map<std::uint32_t, std::string> floatingTexts;
    std::map<std::uint32_t, CompassObjective> compassTexts;
    std::vector<std::uint32_t> mainTargets;
    for (const auto& [objective, quest, instance, state, targets] : listed) {
        const auto objectiveText = ObjectiveText(*objective, instance);
        questtracker::MarkTargets(objectiveText, targets, floatingTexts, compassTexts);
        if (quest->fullName.QEmpty() && quest->data.questType != pipboy::core::kMiscellaneousQuest) continue;
        auto found = std::find_if(live.begin(), live.end(), [&](const questtracker::Quest& row) { return row.id == quest->formID; });
        if (found == live.end()) {
            const auto info = pull::Quest(quest);
            found = live.emplace(live.end());
            found->id = quest->formID;
            if (pipboy::core::ShowsName((info.set & FUSIONHUD_QUEST_CATEGORY) != 0, quest->data.questType)) found->title = QuestTitle(*quest, instance);
            found->type = DisplayType(*quest, info);
            found->state = QuestOutcome(*quest);
            found->timer = info.set & FUSIONHUD_QUEST_TIMER ? info.timer : -1.0F;
        }
        if (found->type == questtracker::DisplayType::kMain)
            for (const auto& [reference, at] : targets) mainTargets.insert(mainTargets.end(), {reference, at});
        const auto timer = pull::Objective(quest, objective->index);
        questtracker::Objective row;
        row.id = objective->index;
        row.title = objectiveText;
        row.state = state;
        row.orObjective = (objective->flags & 1) != 0;
        row.timer = timer.set & FUSIONHUD_OBJECTIVE_TIMER ? timer.timer : -1.0F;
        if (timer.set & FUSIONHUD_OBJECTIVE_PROGRESS) {
            row.progress = timer.progress;
            row.twoWay = timer.twoWay != 0;
            row.left = timer.meterLeft ? timer.meterLeft : "";
            row.right = timer.meterRight ? timer.meterRight : "";
        }
        row.optional = (timer.set & FUSIONHUD_OBJECTIVE_OPTIONAL) && timer.optional;
        if ((timer.set & FUSIONHUD_OBJECTIVE_ALERT) && timer.alert) row.alert = timer.alert;
        found->objectives.push_back(std::move(row));
    }
    std::scoped_lock lock(questMutex);
    floatingObjectiveTexts = std::move(floatingTexts);
    compassObjectives = std::move(compassTexts);
    mainQuestTargets = std::move(mainTargets);
    std::map<std::uint32_t, questtracker::State> ended;
    for (const auto id : questTracker.ShownQuests()) {
        if (std::any_of(live.begin(), live.end(), [&](const questtracker::Quest& row) { return row.id == id; })) continue;
        if (const auto* quest = RE::TESForm::GetFormByID<RE::TESQuest>(id)) ended.emplace(id, QuestOutcome(*quest));
    }
    questRows = questTracker.Update(std::chrono::duration<double>(Clock::now().time_since_epoch()).count(), std::move(live), ended);
}

void RefreshEffects(RE::PlayerCharacter* player)
{
    std::vector<EffectIcon> next;
    std::vector<int> stacks;
    std::map<std::string, bool> fallbackNeeded;
    auto* list = player ? player->GetActiveEffectList() : nullptr;
    if (list) {
        for (const auto& active : list->data) {
            if (!active || !active->effect || !active->effect->effectSetting ||
                active->flags.any(RE::ActiveEffect::Flags::kInactive, RE::ActiveEffect::Flags::kDispelled, RE::ActiveEffect::Flags::kWornOff))
                continue;
            if (active->duration > 0 && active->elapsedSeconds >= active->duration) continue;
            const auto provided = pull::EffectOf(active.get());
            if (provided.hide) continue;
            auto* setting = active->effect->effectSetting;
            const auto has = [&](const RE::BGSKeyword* keyword) {
                return keyword && ((active->spell && static_cast<const RE::BGSKeywordForm*>(active->spell)->HasKeyword(keyword)) ||
                    setting->HasKeyword(keyword));
            };
            std::string icon = provided.icon;
            if (icon.empty())
                if (const auto own = std::find_if(iconKeywords.begin(), iconKeywords.end(), [&](const IconKeyword& row) { return has(row.keyword); });
                    own != iconKeywords.end()) icon = own->icon;
            if (!provided.replaces.empty()) fallbackNeeded[provided.replaces] |= icon.empty();
            if (icon.empty()) continue;
            const float remaining = active->duration > 0 ? std::clamp(1 - active->elapsedSeconds / active->duration, 0.0F, 1.0F) : -1.0F;
            // One card per icon, as FO4 merges its own; an untimed effect keeps the card untimed.
            const auto found = std::find_if(next.begin(), next.end(), [&](const EffectIcon& row) { return row.icon == icon; });
            if (found == next.end()) next.push_back({icon, provided.negative, remaining});
            else {
                found->negative |= provided.negative;
                found->remaining = found->remaining < 0 || remaining < 0 ? -1.0F : std::max(found->remaining, remaining);
            }
        }
    }
    if (player)
        for (const auto& card : pull::EffectCards()) {
            if (card.stacks > 0) {
                stacks.push_back(card.stacks);
                continue;
            }
            const auto found = std::find_if(next.begin(), next.end(), [&](const EffectIcon& row) { return row.icon == card.icon; });
            if (found == next.end()) next.push_back({card.icon, card.negative, card.remaining});
            else found->remaining = card.remaining;
        }
    std::scoped_lock lock(effectMutex);
    effectIcons = std::move(next);
    effectStacks = std::move(stacks);
    replacedEffectCategories.clear();
    for (const auto& [icon, needed] : fallbackNeeded)
        if (!needed) replacedEffectCategories.push_back(icon);
}

// Copied out so the icon lock is never taken under the inventory lock.
RE::BSTSmartPointer<RE::ExtraDataList> EquippedExtra(RE::Actor& actor, RE::TESObjectWEAP& weapon)
{
    RE::BSTSmartPointer<RE::ExtraDataList> extra;
    if (auto* inventory = actor.inventoryList) {
        RE::BSAutoReadLock lock{inventory->rwLock};
        for (auto& item : inventory->data) {
            if (item.object != &weapon) continue;
            for (auto* stack = item.stackData.get(); stack && !extra; stack = stack->nextStack.get())
                if (stack->count && stack->IsEquipped()) extra = stack->extra;
        }
    }
    return extra;
}

std::optional<float> OwnCondition(RE::PlayerCharacter& player, RE::TESObjectWEAP& weapon)
{
    const auto extra = EquippedExtra(player, weapon);
    const auto* health = extra ? extra->GetByType<RE::ExtraHealth>() : nullptr;
    return fusionhud::itemcondition::Of(false, std::nullopt, health ? std::optional{health->health} : std::nullopt, true, true);
}

std::vector<fusionui::screens::hud::IconRun> ConditionArt(RE::PlayerCharacter& player, RE::TESObjectWEAP& weapon)
{
    const auto extra = EquippedExtra(player, weapon);
    auto found = itemicons::Side(weapon, extra.get());
    return found.pending ? std::vector<fusionui::screens::hud::IconRun>{} : std::move(found.runs);
}

// A render still pending keeps the member's last art, so a weapon swap doesn't blink.
void SampleTeamWeapons()
{
    std::vector<std::uint32_t> actors;
    std::map<std::uint32_t, std::vector<fusionui::screens::hud::IconRun>> next;
    {
        std::scoped_lock lock(teamWeaponMutex);
        actors = teamWeaponActors;
        for (const auto id : actors)
            if (const auto kept = teamWeapons.find(id); kept != teamWeapons.end()) next.emplace(id, kept->second);
    }
    for (const auto id : actors) {
        auto* actor = RE::TESForm::GetFormByID<RE::Actor>(id);
        RE::BGSObjectInstance held{nullptr, nullptr};
        if (actor) actor->GetEquippedItem(&held, RE::BGSEquipIndex{0});
        auto* weapon = held.object ? held.object->As<RE::TESObjectWEAP>() : nullptr;
        if (!weapon) {
            next.erase(id);
            continue;
        }
        if (auto found = itemicons::Side(*weapon, EquippedExtra(*actor, *weapon).get()); !found.pending) next[id] = std::move(found.runs);
    }
    std::scoped_lock lock(teamWeaponMutex);
    teamWeapons = std::move(next);
}

// FO4 only shows its explosive counter for 10 s after the count changes, so read the first
// equipped grenade or mine the way its HUDAmmoCountModel does.
int EquippedExplosive(RE::PlayerCharacter& player, bool& mine, RE::TESObjectWEAP*& explosive)
{
    auto* middle = player.currentProcess ? player.currentProcess->middleHigh : nullptr;
    if (!middle) return -1;
    explosive = nullptr;
    {
        const RE::BSAutoLock lock{middle->equippedItemsLock};
        for (const auto& item : middle->equippedItems) {
            auto* weapon = item.item.object ? item.item.object->As<RE::TESObjectWEAP>() : nullptr;
            // TESObjectWEAP::IsThrownWeapon tests type bits, which also matches guns.
            const auto type = weapon ? *weapon->weaponData.type : RE::WEAPON_TYPE::kNone;
            if (type == RE::WEAPON_TYPE::kGrenade || type == RE::WEAPON_TYPE::kMine) {
                explosive = weapon;
                break;
            }
        }
    }
    if (!explosive) return -1;
    mine = *explosive->weaponData.type == RE::WEAPON_TYPE::kMine;
    return static_cast<int>(player.GetInventoryObjectCount(explosive));
}

// The fo76_ marker art draws only in the converted SeventySix.esm's APPALACHIA worldspace; every other place draws
// FO4's. Interiors keep the last exterior's answer.
bool InAppalachia()
{
    static const auto* appalachia = [] {
        auto* data = RE::TESDataHandler::GetSingleton();
        return data ? data->LookupForm<RE::TESWorldSpace>(0x25DA15, "SeventySix.esm") : nullptr;
    }();
    static bool inside{};
    const auto* player = RE::PlayerCharacter::GetSingleton();
    const auto* cell = player ? player->GetParentCell() : nullptr;
    if (appalachia && cell && cell->IsExterior()) inside = cell->worldSpace == appalachia;
    return appalachia && inside;
}

// fCompMarkerHeight, the unit compass icons are sized in. The captured icon height is already the engine's
// CalculateLocationMarkerScale result (fCompMarkerHeight * percent), so dividing by this gives the share styles draw.
double LargestLocationMarker()
{
    static const auto* height = RE::GetINISetting("fCompMarkerHeight:Interface");
    return height ? height->GetFloat() : hudrules::kCompassMarkerHeight;
}

// FO4 has no feed for a hostile under the crosshair: a physics pick never resolves to the actor and
// NiCamera::ViewPointToRay(0.5, 0.5) points 20-50 degrees off. Each loaded actor's upright outline is projected with
// WorldPtToScreenPt3 (the projection the damage numbers use); the nearest one covering the screen centre, within the
// weapon's effective range and visible to the player, is the target.
bool CrosshairOnHostile(RE::PlayerCharacter& player, const RE::TESObjectWEAP::InstanceData& weapon)
{
    auto* camera = RE::Main::WorldRootCamera();
    const auto* processes = RE::ProcessLists::GetSingleton();
    if (!camera || !processes) return false;
    float range = weapon.maxRange;
    if (!weapon.rangedData) {
        auto* settings = RE::GameSettingCollection::GetSingleton();
        const auto* distance = settings ? settings->GetSetting("fCombatDistance") : nullptr;
        range = weapon.reach * (distance && distance->GetType() == RE::Setting::SETTING_TYPE::kFloat ? distance->GetFloat() : 141.0F);
    }
    if (!std::isfinite(range) || range <= 0) return false;
    const RE::NiPoint3 eye = camera->world.translate;
    const RE::NiPoint3 feet = player.GetPosition();
    // fusionui's projection into a unit viewport (y down); the outline test only needs where the centre falls, and
    // the huge margin keeps corners that are off screen when the actor is close.
    const auto project = [](const RE::NiPoint3& point, crosshair::Screen& screen) {
        const auto at = fusionui::fo4::hud::Project(point.x, point.y, point.z, ImVec2{1.0F, 1.0F}, 1e9F);
        if (!at) return false;
        screen.x = at->x;
        screen.y = at->y;
        return true;
    };
    RE::Actor* nearest{};
    float nearestDistance = std::numeric_limits<float>::infinity();
    for (const auto& handle : processes->highActorHandles) {
        const auto target = handle.get();
        auto* actor = target.get();
        const auto* model = actor && actor != &player && !actor->IsDead(false) ? actor->Get3D() : nullptr;
        if (!model) continue;
        const auto position = actor->GetPosition();
        if ((position - feet).Length() > range) continue;
        const auto& sphere = model->worldBound;
        const auto body = crosshair::BodyFromSphere({position.x, position.y, position.z},
            {sphere.center.x, sphere.center.y, sphere.center.z}, sphere.fRadius);
        const auto outline = body ? crosshair::Outline(*body, {eye.x, eye.y, eye.z}) : std::nullopt;
        if (!outline) continue;
        std::array<crosshair::Screen, 4> corners{};
        bool projected = true;
        for (std::size_t i = 0; i < corners.size(); ++i)
            projected = projected && project({(*outline)[i].x, (*outline)[i].y, (*outline)[i].z}, corners[i]);
        const float distance = (sphere.center - eye).Length();
        if (projected && crosshair::CoversCenter(corners) && distance < nearestDistance) {
            nearest = actor;
            nearestDistance = distance;
        }
    }
    bool picked{};
    return nearest && nearest->GetHostileToActor(&player) && player.HasLOSToTarget(nearest, &picked);
}

std::pair<std::string, std::string> CurrentPlace(RE::PlayerCharacter& player, bool fo76);

// FO4 draws the power armor marker itself behind this ini switch; off (or hints only) gives the user's own value back.
void SyncPowerArmorCompassMarker(bool ours)
{
    if (auto* setting = RE::GetINISetting("bShowPowerArmorCompassMarker:Interface");
        setting && setting->GetType() == RE::Setting::SETTING_TYPE::kBinary) {
        static const bool stock = setting->GetBinary();
        setting->SetBinary(stock || ours);
    }
}

// Native Equipment Condition's [HUD] bHudBarFlipped, from its NEC.ini and the NEC_custom.ini its MCM page writes
// (later file wins). It has no API for other plugins. Read again only when a file changes.
bool NecWeaponBarFlipped()
{
    if (!GetModuleHandleW(L"NEC.dll")) return false;
    static const std::filesystem::path files[]{std::filesystem::absolute("Data/F4SE/Plugins/NEC/Config/NEC.ini"),
                                               std::filesystem::absolute("Data/F4SE/Plugins/NEC/Config/NEC_custom.ini")};
    static std::filesystem::file_time_type seen[std::size(files)]{};
    static bool flipped{};
    bool changed = false;
    for (std::size_t i = 0; i < std::size(files); ++i) {
        std::error_code error;
        auto time = std::filesystem::last_write_time(files[i], error);
        if (error) time = {};
        changed |= time != seen[i];
        seen[i] = time;
    }
    if (!changed) return flipped;
    flipped = false;
    for (const auto& file : files) {
        wchar_t value[8]{};
        GetPrivateProfileStringW(L"HUD", L"bHudBarFlipped", L"", value, static_cast<DWORD>(std::size(value)), file.c_str());
        if (*value) flipped = _wcsicmp(value, L"true") == 0 || _wcsicmp(value, L"1") == 0;
    }
    return flipped;
}

void Sample(std::uint64_t token)
{
    queued = false;
    if (!loaded || token != epoch) return;
    static Clock::time_point nextSettings{};
    static std::uint64_t seenEpoch = ~std::uint64_t{};
    static Clock::time_point nextPresentation{};
    static nameplates::Options nameplateOptions;
    static bool conditionEnabled{true}, conditionArtEnabled{}, showEquippedWeapon{};
    static std::string magickaSetting{"auto"};
    const auto now = Clock::now();
    if (now >= nextSettings || token != seenEpoch) {
        const auto ini = settings::Effective();
        healthEnabled = ini->GetBool("Status", "bEnabled", true);
        objectivePopups = ini->GetBool("Status", "bObjectivePopups", false);
        notificationsEnabled = ini->GetBool("Notifications", "bEnabled", true);
        currency::SetEnabled(ini->GetBool("Notifications", "bCurrencyPopups", true));
        fusionui::screens::hud::SetCurrencyColors(ini->GetBool("Notifications", "bCurrencyColors", false));
        fusionui::screens::hud::SetReverseBars(ini->GetBool("Status", "bReverseBars", false));
        fusionui::screens::hud::SetNecWeaponBarFlipped(NecWeaponBarFlipped());
        fusionui::screens::hud::SetConditionDirection(ini->GetString("WeaponCondition", "sDirection", "auto"));
        locationEnabled = ini->GetBool("LocationName", "bEnabled", true);
        subtitlesEnabled = ini->GetBool("Subtitles", "bEnabled", true);
        fusionui::screens::hud::SetSubtitleBackground(ini->GetBool("Subtitles", "bBackground", false));
        experienceEnabled = ini->GetBool("Experience", "bEnabled", true);
        clockwidget::Sync();
        deathtracker::Sync();
        fusionui::screens::hud::AddCarryWeightElement(FUSIONUI_HudElements());
        const auto gameBool = [](const char* name) {
            const auto* setting = RE::GetINISetting(name);
            return !setting || setting->GetType() != RE::Setting::SETTING_TYPE::kBinary || setting->GetBinary();
        };
        generalSubtitles = gameBool("bGeneralSubtitles:Interface");
        dialogueSubtitles = gameBool("bDialogueSubtitles:Interface");
        {
            contextual::Settings read;
            read.enabled = ini->GetBool("ContextualHUD", "bEnabled", false);
            for (std::size_t i = 0; i < contextual::kElements; ++i) {
                const auto fallback = contextual::DefaultMode(static_cast<contextual::Element>(i));
                read.modes[i] = contextual::ParseMode(
                    ini->GetString("ContextualHUD", contextual::kKeys[i], fallback == contextual::Mode::Always ? "always" : "contextual"), fallback);
            }
            read.delay = static_cast<float>(std::clamp(ini->GetFloat("ContextualHUD", "fFadeDelay", contextual::kDefaultDelay), 0.0, 30.0));
            read.fade = static_cast<float>(std::clamp(ini->GetFloat("ContextualHUD", "fFadeDuration", contextual::kDefaultFade), 0.0, 5.0));
            read.healthBelow = static_cast<float>(std::clamp(ini->GetFloat("ContextualHUD", "fHealthShowBelow", 0.0), 0.0, 100.0) / 100);
            read.actionPointsBelow = static_cast<float>(std::clamp(ini->GetFloat("ContextualHUD", "fActionPointsShowBelow", 0.0), 0.0, 100.0) / 100);
            std::scoped_lock lock(contextualMutex);
            contextualSettings = read;
        }
        hideAmmo = ini->GetBool("Status", "bHideAmmo", false);
        hideGrenades = ini->GetBool("Status", "bHideGrenades", false);
        hideNeeds = ini->GetBool("Status", "bHideNeeds", false);
        using fusionhud::readouts::ParseShow;
        showHygiene = ParseShow(ini->GetString("Status", "sHygieneMeter", "auto"));
        showBodyTemperature = ParseShow(ini->GetString("Status", "sBodyTemperature", "auto"));
        showAmbientTemperature = ParseShow(ini->GetString("Status", "sOutsideTemperature", "auto"));
        showWindSpeed = ParseShow(ini->GetString("Status", "sWindSpeed", "auto"));
        const auto units = ini->GetString("Status", "sTemperatureUnits", "auto");
        readoutUnits = units == "imperial" ? 1 : units == "metric" ? 2 : 0;
        carryWeightOutsideSurvival = ini->GetBool("Status", "bCarryWeightAlways", false);
        carryWeightNear = static_cast<float>(std::clamp(ini->GetFloat("Status", "fCarryWeightWarning", 90.0), 1.0, 100.0) / 100);
        questDetails = ini->GetBool("Status", "bQuestDetails", true);
        dotIcons = ini->GetBool("Status", "bDotIcons", true);
        healthBarSegments = ini->GetBool("Status", "bHealthBarSegments", true);
        edgeHitFlash = ini->GetBool("Status", "bEdgeHitFlash", true);
        stockWidgets = ini->GetBool("Status", "bStockWidgets", true);
        limbFigureSeconds = static_cast<float>(std::clamp(ini->GetFloat("Status", "fLimbFigureSeconds", 0.0), 0.0, 60.0));
        powerArmorNormalHud = ini->GetBool("Status", "bPowerArmorNormalHud", false);
        healPopup = ini->GetBool("Heal", "bPopup", true);
        dynamicGrenadeIcon = ini->GetBool("Status", "bDynamicGrenadeIcon", true);
        showAmmoName = ini->GetBool("Status", "bShowAmmoName", false);
        showGrenadeName = ini->GetBool("Status", "bShowGrenadeName", false);
        quickLootHidden = ini->GetBool("QuickLoot", "bHideCompletely", false);
        fusionui::SetHudCrt(ini->GetBool("General", "bCrtEffect", false));
        shadowOpacity = static_cast<float>(std::clamp(static_cast<int>(ini->GetInt("General", "iShadowOpacity", 100)), 0, 100)) / 100;
        redDamageNumbers = hudrules::RedDamageNumbers(ini->GetString("DamageNumbers", "sColor", "hud"));
        bounceDamageNumbers = ini->GetString("DamageNumbers", "sAnimation", "style") == "bounce";
        damageNumberScale = std::clamp(static_cast<float>(ini->GetFloat("DamageNumbers", "fScale", 1.0)), 0.5F, 3.0F);
        advancedCompass = ini->GetBool("Compass", "bEnabled", false);
        compassPowerArmor = ini->GetBool("Compass", "bPowerArmor", false);
        compassLocationNames = ini->GetBool("Compass", "bLocationNames", false);
        compassQuestLabels = ini->GetBool("Compass", "bQuestLabels", false);
        compassEnemyDistance = ini->GetBool("Compass", "bEnemyDistance", false);
        compassShowDistances = ini->GetBool("Compass", "bShowDistances", true);
        compassEnemyNames = ini->GetBool("Compass", "bEnemyNames", false);
        compassEnemyLevels = ini->GetBool("Compass", "bEnemyLevels", false);
        compassHeightArrows = hudrules::HeightArrowsMode(ini->GetString("Compass", "sHeightArrows", "off"));
        distanceUnits = hudrules::DistanceUnitsMode(ini->GetString("Status", "sDistanceUnits", "metric"));
        locationIcons = ini->GetBool("Status", "bCompassLocationIcons", true);
        compassChevrons = ini->GetString("Compass", "sArrowStyle", "modern") == "vanilla";
        const auto relationColor = [&](const char* preset, const std::string& key, const char* fallback, unsigned custom) {
            const auto channel = [&](const char* suffix, unsigned value) {
                return static_cast<unsigned>(
                    std::clamp(static_cast<int>(ini->GetInt("Compass", (key + suffix).c_str(), static_cast<int>(value))), 0, 255));
            };
            const auto rgb = channel("R", custom >> 16 & 0xFF) << 16 | channel("G", custom >> 8 & 0xFF) << 8 | channel("B", custom & 0xFF);
            return hudrules::CompassColor(ini->GetString("Compass", preset, fallback), rgb);
        };
        compassTeamColor = relationColor("sTeamColor", "iTeamColor", "cyan", 0x5EDBFF);
        compassAllyColor = relationColor("sFollowerColor", "iFollowerColor", "green", 0x6EE06E);
        compassTeamOwn = ini->GetString("Compass", "sTeamColor", "cyan") == "custom";
        compassAllyOwn = ini->GetString("Compass", "sFollowerColor", "green") == "custom";
        compassNeutralColor = relationColor("sNeutralColor", "iNeutralColor", "yellow", 0xFFE14D);
        SyncPowerArmorCompassMarker(CompassPowerArmor() && !settings::Standby());
        conditionEnabled = ini->GetBool("WeaponCondition", "bEnabled", true);
        conditionArtEnabled = ini->GetString("WeaponCondition", "sStyle", "bar") == "weapon";
        showEquippedWeapon = ini->GetBool("Status", "bShowEquippedWeapon", false);
        {
            using Label = fusionui::screens::hud::ConditionLabel;
            const auto label = ini->GetString("WeaponCondition", "sLabel", "style");
            std::scoped_lock lock(weaponIconMutex);
            conditionLabel = label == "icon" ? Label::Icon : label == "text" ? Label::Text : label == "both" ? Label::Both : label == "none" ? Label::None : Label::Style;
            conditionPercent = ini->GetBool("WeaponCondition", "bShowPercent", false);
            conditionSwap = ini->GetBool("WeaponCondition", "bSwapSides", false);
            conditionNewVegas = ini->GetString("WeaponCondition", "sStyle", "bar") == "nv";
        }
        magickaSetting = ini->GetString("Status", "sMagickaBar", "auto");
        itemHoverDetails = ini->GetBool("ItemHover", "bEnabled", true);
        itemHoverStats = ini->GetBool("ItemHover", "bStats", true);
        cardValuePerWeight = ini->GetBool("ItemHover", "bValuePerWeight", true);
        cardAmmo = ini->GetBool("ItemHover", "bAmmo", true);
        crosshairEnabled = ini->GetBool("Crosshair", "bEnabled", true);
        alwaysDot = ini->GetBool("Crosshair", "bAlwaysDot", false);
        hideHolsteredDot = ini->GetBool("Crosshair", "bHideHolsteredDot", false);
        hideCrosshair = ini->GetBool("Crosshair", "bHideCrosshair", false);
        hideDot = ini->GetBool("Crosshair", "bHideDot", false);
        crosshairNoBloom = ini->GetBool("Crosshair", "bNoBloom", false);
        weaponReticles = ini->GetBool("Crosshair", "bWeaponReticles", false);
        hitMarkerStyle = static_cast<int>(fusionui::core::hud::ParseHitMarkerStyle(ini->GetString("Crosshair", "sHitMarker", "auto")));
        crosshairSet = static_cast<int>(fusionui::core::hud::ParseCrosshairSet(ini->GetString("Crosshair", "sStyle", "auto")));
        crosshairFirstPerson = static_cast<int>(hudrules::ParseCameraCrosshair(ini->GetString("Crosshair", "sFirstPerson", "default")));
        crosshairThirdPerson = static_cast<int>(hudrules::ParseCameraCrosshair(ini->GetString("Crosshair", "sThirdPerson", "default")));
        killMarkers = ini->GetBool("Crosshair", "bKillMarker", true);
        for (std::size_t i = 0; i < worldMarkersShown.size(); ++i)
            worldMarkersShown[i] = ini->GetBool("WorldMarkers", hudrules::kWorldMarkerSettings[i], true);
        questMarkerDistance = static_cast<float>(std::clamp(ini->GetFloat("WorldMarkers", "fQuestDistance", 0.0), 0.0, 200000.0));
        const bool dots = advancedCompass && healthEnabled;
        compass::Configure({dots && ini->GetBool("Compass", "bFollowers", false), dots && ini->GetBool("Compass", "bNeutrals", false),
                            dots && ini->GetBool("Compass", "bTeam", false), ini->GetString("Compass", "sNeutralFilter", "all") == "notable"});
        corpses::Configure(dots && ini->GetBool("Compass", "bCorpses", false), corpses::ParseFilter(ini->GetString("Compass", "sCorpseFilter", "kills")));
        corpses::highlight::Configure(ini->GetBool("CorpseHighlight", "bEnabled", true),
                                      corpses::highlight::ParseUnhighlight(ini->GetString("CorpseHighlight", "sUnhighlight", "inspect")),
                                      corpses::ParseFilter(ini->GetString("CorpseHighlight", "sFilter", "kills")));
        damage::SetEnabled(ini->GetBool("DamageNumbers", "bEnabled", true));
        quickLootEnabled = ini->GetBool("QuickLoot", "bEnabled", true);
        quickLootStats = ini->GetBool("QuickLoot", "bStats", false);
        quickLootFit = ini->GetBool("QuickLoot", "bFitToItems", true);
        quickLootEmptyRow = ini->GetBool("QuickLoot", "bEmptyRow", true);
        const auto teamChannel = [&](const char* key, int fallback) {
            return static_cast<std::uint32_t>(std::clamp(static_cast<int>(ini->GetInt("Healthbars", key, fallback)), 0, 255));
        };
        nameplateOptions = {ini->GetBool("Healthbars", "bEnemies", false),
            ini->GetBool("Healthbars", "bAllies", false), ini->GetBool("Healthbars", "bNeutrals", false),
            ini->GetBool("TargetPanel", "bEnabled", true), ini->GetBool("Healthbars", "bTeamColor", false),
            teamChannel("iTeamColorR", 94) << 16 | teamChannel("iTeamColorG", 219) << 8 |
                teamChannel("iTeamColorB", 255)};
        nameplateOptions.targetWeapon = ini->GetBool("TargetPanel", "bWeapon", true);
        nameplateOptions.onlyAfterDamage = ini->GetBool("Healthbars", "bOnlyAfterDamage", false);
        nameplateOptions.uppercaseNames = ini->GetBool("Healthbars", "bUppercaseNames", false);
        nextSettings = now + std::chrono::seconds(1);
    }
    auto* player = RE::PlayerCharacter::GetSingleton();
    const auto healthTarget = HealthTarget();
    nameplates::Sample(player, healthTarget.get(), nameplateOptions);
    {
        auto mine = dotIcons && player ? nameplates::Dots(*player) : std::vector<std::string>{};
        auto theirs = dotIcons && healthTarget ? nameplates::Dots(*healthTarget) : std::vector<std::string>{};
        std::scoped_lock lock(dotMutex);
        playerDots = std::move(mine);
        targetDots = std::move(theirs);
        targetDotsId = healthTarget ? healthTarget->formID : 0;
    }
    compass::SampleTeam();
    RefreshFusionCore(player);
    magicka::Sample(player, magickaSetting);
    if (now >= nextPresentation || token != seenEpoch) {
        const auto status = pull::Status();
        RefreshNeeds(status);
        RefreshPresentation(player, status);
        carryWeight = player ? player->GetWeightInContainer() : -1;
        maxCarryWeight = player ? player->GetActorValue(*RE::ActorValue::GetSingleton()->carryWeight) : -1;
        nextPresentation = now + std::chrono::milliseconds(500);
    }
    seenEpoch = token;
    RE::BGSObjectInstance equipped{nullptr, nullptr};
    if (player) player->GetEquippedItem(&equipped, RE::BGSEquipIndex{0});
    const auto* weapon = equipped.object ? equipped.object->As<RE::TESObjectWEAP>() : nullptr;
    const auto* weaponData = weapon ? (equipped.instanceData ? static_cast<RE::TESObjectWEAP::InstanceData*>(equipped.instanceData.get()) : &weapon->weaponData) : nullptr;
    // Non-playable ammo belongs to tools that recharge: the vanilla HUD counts it as 0.
    constexpr std::uint32_t kNonPlayableAmmo = 2;
    ammoDrawn = token == epoch && weaponData && weaponData->ammo && (weaponData->ammo->data.flags & kNonPlayableAmmo) == 0 && player->GetWeaponMagicDrawn();
    if (ammoDrawn) mwb::SampleMode(weaponData->flags.all(RE::WEAPON_FLAGS::kAutomatic),
                                 weaponData->flags.all(RE::WEAPON_FLAGS::kHoldInputToPower), weaponData->fullPowerSeconds);
    // The hit test drops single samples (animated bounds, a LOS miss while firing); hold red 0.3 s so it doesn't flicker.
    static Clock::time_point hostileUntil{};
    weaponOut = token == epoch && player && player->GetWeaponMagicDrawn();
    if (const auto* camera = RE::PlayerCamera::GetSingleton()) firstPersonCamera = camera->QCameraEquals(RE::CameraState::kFirstPerson);
    {
        // The Contextual HUD's show-all triggers: ActorState's gun state (ReloadStateChangeHandler, AttackStateChangeHandler)
        // and melee attack state, its sprint and the player's combat state.
        const RE::ActorState* state = token == epoch && player ? player : nullptr;
        const auto gun = state ? state->gunState : RE::GUN_STATE::kDrawn;
        playerReloading = gun == RE::GUN_STATE::kReloading;
        playerAttacking = gun == RE::GUN_STATE::kFire || gun == RE::GUN_STATE::kFireSighted || gun == RE::GUN_STATE::kThrowing ||
                          (state && state->meleeAttackState != 0);
        playerSprinting = state && state->DoGetSprinting();
        playerInCombat = state && player->IsInCombat();
        equippedWeaponId = weapon ? weapon->formID : 0;
    }
    {
        const auto picked = weaponReticles && weaponData
            ? hudrules::WeaponReticle([&](std::string_view k) { return weaponData->keywords && weaponData->keywords->HasKeywordString(k); },
                                      weaponData->type == RE::WEAPON_TYPE::kBow)
            : std::string_view{};
        std::scoped_lock lock(crosshairMutex);
        weaponReticle = picked;
    }
    const bool aiming = crosshairEnabled && token == epoch && weaponData && player->GetWeaponMagicDrawn();
    const bool hostileTarget = RefreshCombatMeters(player, token);
    if (aiming && (hostileTarget || CrosshairOnHostile(*player, *weaponData))) hostileUntil = now + std::chrono::milliseconds(300);
    crosshairHostile = aiming && now < hostileUntil;
    bool mine{};
    RE::TESObjectWEAP* explosive{};
    explosiveCount = token == epoch && player && player->GetWeaponMagicDrawn() ? EquippedExplosive(*player, mine, explosive) : -1;
    explosiveMine = mine;
    {
        itemicons::Runs runs;
        if (explosiveCount > 0 && explosive && dynamicGrenadeIcon) {
            auto made = itemicons::Thrown(*explosive);
            runs = itemicons::ThrownIconRuns(made.pending ? itemicons::Runs{} : std::move(made.runs), itemicons::ListRuns(explosive->formID, false));
        }
        std::string name{explosiveCount > 0 && explosive && showGrenadeName ? RE::TESFullName::GetFullName(*explosive) : ""};
        std::scoped_lock lock(weaponIconMutex);
        explosiveRuns = std::move(runs);
        explosiveName = std::move(name);
    }
    RefreshEffects(player);
    if (token == epoch && player) {
        const auto* values = RE::ActorValue::GetSingleton();
        auto* gameSettings = RE::GameSettingCollection::GetSingleton();
        const auto gameInt = [&](std::string_view name, int fallback) {
            const auto* setting = gameSettings ? gameSettings->GetSetting(name) : nullptr;
            return setting && setting->GetType() == RE::Setting::SETTING_TYPE::kInt ? setting->GetInt() : fallback;
        };
        PlayerExperience sampled{player->GetLevel(), values && values->experience ? player->GetActorValue(*values->experience) : 0.0F,
                                 gameInt("iXPBase", 200), gameInt("iXPBumpBase", 75)};
        playerLevel = std::max(1, sampled.level);
        std::uint32_t crippled = 0, bit = 1;
        if (values)
            for (auto* limb : {values->perceptionCondition, values->enduranceCondition, values->leftAttackCondition, values->rightAttackCondition,
                               values->leftMobiltyCondition, values->rightMobilityCondition, values->brainCondition}) {
                if (limb && player->GetActorValue(*limb) <= 0) crippled |= bit;
                bit <<= 1;
            }
        crippledLimbs = crippled;
        auto place = CurrentPlace(*player, InAppalachia());
        {
            std::scoped_lock lock(placeMutex);
            currentPlace = std::move(place);
        }
        std::scoped_lock lock(experienceMutex);
        playerExperience = sampled;
    }
    if (token == epoch && loaded) SampleTeamWeapons();
    auto equippedWeapon = conditionEnabled && player ? pull::EquippedWeapon() : pull::Weapon{};
    auto* armed = equipped.object ? equipped.object->As<RE::TESObjectWEAP>() : nullptr;
    if (conditionEnabled && armed && !(equippedWeapon.set & FUSIONHUD_WEAPON_CONDITION))
        if (const auto own = OwnCondition(*player, *armed)) {
            equippedWeapon.condition = *own;
            equippedWeapon.set |= FUSIONHUD_WEAPON_CONDITION;
        }
    if (equippedWeapon.iconKey.empty() && conditionEnabled && armed)
        equippedWeapon.iconKey = itemicons::Key(*armed, EquippedExtra(*player, *armed).get());
    const auto icon = pull::IconFor(equippedWeapon.iconKey);
    auto art = conditionArtEnabled && armed && (equippedWeapon.set & FUSIONHUD_WEAPON_CONDITION) ? ConditionArt(*player, *armed)
                                                                                                 : std::vector<fusionui::screens::hud::IconRun>{};
    auto shownArt = showEquippedWeapon && armed && art.empty() ? ConditionArt(*player, *armed) : std::vector<fusionui::screens::hud::IconRun>{};
    RE::BGSObjectInstance offhand{nullptr, nullptr};
    if (player) player->GetEquippedItem(&offhand, RE::BGSEquipIndex{1});
    auto* leftWeapon = offhand.object ? offhand.object->As<RE::TESObjectWEAP>() : nullptr;
    if (conditionEnabled && leftWeapon && !(equippedWeapon.set & FUSIONHUD_WEAPON_LEFT_CONDITION))
        if (const auto own = OwnCondition(*player, *leftWeapon)) {
            equippedWeapon.leftCondition = *own;
            equippedWeapon.set |= FUSIONHUD_WEAPON_LEFT_CONDITION;
        }
    const auto* leftData = leftWeapon ? (offhand.instanceData ? static_cast<RE::TESObjectWEAP::InstanceData*>(offhand.instanceData.get()) : &leftWeapon->weaponData) : nullptr;
    std::optional<hudrules::LeftGun> gun;
    if (token == epoch && leftData && leftData->ammo && player->GetWeaponMagicDrawn()) {
        const auto loadedRounds = [&](std::uint32_t hand) { return static_cast<int>(player->GetCurrentAmmoCount(RE::BGSEquipIndex{hand})); };
        const bool shared = weaponData && weaponData->ammo == leftData->ammo;
        const int clip = loadedRounds(1), held = static_cast<int>(player->GetInventoryObjectCount(leftData->ammo));
        gun = hudrules::LeftGun{clip, std::max(0, held - clip - (shared ? loadedRounds(0) : 0)), shared};
    }
    // The instance data's ammo, so an OMOD that changes the rounds (a receiver, a conversion) shows its own.
    const auto rounds = [](const RE::TESObjectWEAP::InstanceData* data) { return data && data->ammo ? RE::TESFullName::GetFullName(*data->ammo) : ""; };
    auto shownAmmo = showAmmoName ? hudrules::AmmoNames(ammoDrawn ? rounds(weaponData) : "", gun ? rounds(leftData) : "") : std::string{};
    const bool leftWorn = leftWeapon && (equippedWeapon.set & FUSIONHUD_WEAPON_LEFT_CONDITION);
    auto leftArt = conditionArtEnabled && leftWorn ? ConditionArt(*player, *leftWeapon) : std::vector<fusionui::screens::hud::IconRun>{};
    std::scoped_lock lock(weaponIconMutex);
    if (token == epoch && loaded) {
        durability = equippedWeapon.set & FUSIONHUD_WEAPON_CONDITION ? equippedWeapon.condition : -1.0F;
        conditionThreshold = equippedWeapon.conditionThreshold;
        leftConditionThreshold = equippedWeapon.leftConditionThreshold;
        conditionArt = std::move(art);
        equippedArt = std::move(shownArt);
        leftDurability = leftWorn ? equippedWeapon.leftCondition : -1.0F;
        leftConditionArt = std::move(leftArt);
        leftGun = gun;
        ammoName = std::move(shownAmmo);
        if (icon && !icon->pending) {
            weaponRuns = icon->runs;
            weaponRunsGrid = icon->grid;
        } else if (!icon) {
            weaponRuns.clear();
        }
    }
}

// The full sample runs at 10 Hz; the world anchors over heads follow their actors every frame or they step.
void Track(std::uint64_t token)
{
    tracking = false;
    if (!loaded || token != epoch) return;
    // Every frame: at Sample's ten a second a draining or refilling bar moves in visible steps.
    RefreshMeters(RE::PlayerCharacter::GetSingleton());
    nameplates::Track();
    if (const auto target = HealthTarget()) {
        const auto head = nameplates::HeadAnchor(*target);
        std::scoped_lock lock(combatMutex);
        if (combatMeters.enemyWorld && combatMeters.enemyId == target->formID) combatMeters.enemyWorld = head;
    }
    static REL::Relocation<void**> caster{ids::ViewCaster::Singleton};
    static REL::Relocation<RE::ObjectRefHandle* (*)(void*, RE::ObjectRefHandle*)> pick{ids::ViewCaster::QActivatePickRef};
    RE::ObjectRefHandle handle;
    if (*caster) {
        const auto* result = pick(*caster, &handle);
        if (result && result != &handle) handle = *result;
    }
    // FO4 reds the stock rollover when activating the crosshair's reference is a crime (the "Steal" verb's own test).
    const auto picked = handle.get();
    const bool crime = picked && picked->IsCrimeToActivate();
    // Leaving power armor frees the dash NIF the dial is read from.
    auto dial = RE::PowerArmor::PlayerInPowerArmor() && !powerArmorNormalHud ? powerarmorhud::CompassDial() : std::nullopt;
    const auto* player = RE::PlayerCharacter::GetSingleton();
    const auto* cell = player ? player->GetParentCell() : nullptr;
    const float north = cell ? cell->GetNorthRotation() : 0.0F;
    std::scoped_lock lock(trackMutex);
    activateTarget = {handle, crime};
    compassDial = dial;
    compassNorth = north;
}

void QueueSample()
{
    const auto* tasks = F4SE::GetTaskInterface();
    if (tasks && !tracking.exchange(true)) tasks->AddTask([token = epoch.load()] { Track(token); });
    const auto now = Clock::now();
    if (now < nextSample) return;
    nextSample = now + std::chrono::milliseconds(100);
    if (queued.exchange(true)) return;
    if (tasks) tasks->AddTask([token = epoch.load()] { Sample(token); });
    else queued = false;
}

// In power armor HUDMenu hides its compass and PowerArmorHUDMenu draws its own, which then
// follows the same HUD modes.
bool PowerArmorCompassShown()
{
    const auto menu = menurefs::Get("PowerArmorHUDMenu");
    Value compass;
    const bool found = menu && menu->OnStack() && menu->menuObj.IsObject() &&
        menu->menuObj.GetMember("CompassWidget_mc", &compass) && compass.IsDisplayObject();
    const bool shown = found && Boolean(compass, "visible");
    static std::optional<bool> logged;
    if (logged != shown) {
        logged = shown;
        spdlog::info("status HUD: power armor compass {} (menu {})", found ? (shown ? "shown" : "hidden") : "not found",
            menu && menu->OnStack() ? "open" : "closed");
    }
    return shown;
}

// Unlike HUDMenu's, this lease is not lifted around its menu's advance; that advance captures it.
void LeasePowerArmorCompass(bool hide)
{
    const auto menu = menurefs::Get("PowerArmorHUDMenu");
    Value root;
    const double generation = Generation(menu ? menu->uiMovie.get() : nullptr, root);
    Restore(armorLeases, generation);
    if (generation <= 0) return;
    const bool hidden = hide && SuppressPowerArmorCompass(generation, root);
    const std::string_view status = hidden ? "hidden" : hide ? "could not be hidden" : "shown";
    static std::string_view logged;
    if (logged != status) {
        logged = status;
        spdlog::info("status HUD: stock power armor compass markers {}", status);
    }
}

// FO4 keeps rendering HUDMenu under the Pip-Boy, dialogue and its other HUD modes and hides the
// widgets per mode instead; its HP and AP meters also hide while full. The compass follows the
// modes without fading, so it gates the native HUD. VATS hides the compass but keeps the meters, and so does a vertibird ride.
bool InHUDMode(const RE::HUDMenu& menu, std::string_view name)
{
    return std::any_of(menu.hudModes.begin(), menu.hudModes.end(),
        [&](const RE::HUDModeType& mode) { return std::string_view{mode.modeString.c_str()} == name; });
}

// Seated in a vehicle: a vertibird ride or a B21_Vehicles car pushes VertibirdMode. FO4's widgets follow only the top
// mode, so one pushed over it (the Pip-Boy's) hides the HUD again.
bool Riding(const RE::HUDMenu& menu)
{
    return !menu.hudModes.empty() && std::string_view{menu.hudModes.back().modeString.c_str()} == "VertibirdMode";
}

// Seated in furniture: SitWaitMenu pushes SitWaitMode, which hides FO4's compass and status meters but keeps its notices
// and prompts, so the frame stays up with the widgets' own fades.
bool Sitting(const RE::HUDMenu& menu)
{
    return !menu.hudModes.empty() && std::string_view{menu.hudModes.back().modeString.c_str()} == "SitWaitMode";
}

// FO4's own compass setting; power armor's compass ignores it.
bool CompassOff()
{
    static const auto* setting = RE::GetINISetting("bShowCompass:Interface");
    return setting && !setting->GetBinary() && !RE::PowerArmor::PlayerInPowerArmor();
}

// The HUD modes FO4 shows its compass in.
bool CompassMode(const RE::HUDMenu& menu)
{
    if (InHUDMode(menu, "DialogueCameraMode")) return false;
    const std::string_view top{menu.hudModes.empty() ? "All" : menu.hudModes.back().modeString.c_str()};
    return top == "All" || top == "ActivateTypeMode" || top == "IronSights" || top == "CharGen_WalkingToVault";
}

// The HUD modes FO4 updates its explosive warnings in. Outside them (VATS, a ride, a seat) it only fades the widget and
// leaves each warning visible where it last pointed.
bool ExplosiveMode(const RE::HUDMenu& menu)
{
    if (InHUDMode(menu, "DialogueCameraMode")) return false;
    const std::string_view top{menu.hudModes.empty() ? "All" : menu.hudModes.back().modeString.c_str()};
    return top == "All" || top == "ActivateTypeMode" || top == "IronSights" || top == "PowerArmor" || top == "ScopeMenu";
}

bool StockHUDShown(const RE::HUDMenu& menu, Value& root)
{
    if (InHUDMode(menu, "VATS") || Riding(menu) || Sitting(menu)) return true;
    if (RE::PowerArmor::PlayerInPowerArmor()) return PowerArmorCompassShown();
    Value bottom, compass;
    if (!root.GetMember("BottomCenterGroup_mc", &bottom) || !Boolean(bottom, "visible")) return false;
    if (CompassOff()) {
        auto* player = RE::PlayerCharacter::GetSingleton();
        return CompassMode(menu) && player && !player->IsDead(false);
    }
    return bottom.GetMember("CompassWidget_mc", &compass) && Boolean(compass, "visible");
}

// In play with FO4's HUD up but its compass hidden: getting into or out of furniture or power armor, a scene that
// disables movement. FO4 keeps its notices up there and fades its meters out over several frames, so the native HUD
// follows those stock fades instead of handing them back.
bool InPlay(const RE::HUDMenu& menu)
{
    const auto* ui = RE::UI::GetSingleton();
    const auto* player = RE::PlayerCharacter::GetSingleton();
    return ui && ui->menuMode == 0 && player && !player->IsDead(false) && !conversationMode && !NoticesOverMenu() &&
           !InHUDMode(menu, "ScopeMenu") && !InHUDMode(menu, "PauseMode");
}

bool StockMetersShowing(Value& root)
{
    constexpr std::pair<const char*, const char*> kMeters[] = {
        {"LeftMeters_mc", "HPMeter_mc"}, {"LeftMeters_mc", "RadsMeter_mc"}, {"RightMeters_mc", "ActionPointMeter_mc"},
        {"RightMeters_mc", "AmmoCount_mc"}, {"RightMeters_mc", "ExplosiveAmmoCount_mc"}, {"RightMeters_mc", "HUDActiveEffectsWidget_mc"},
        {"TopCenterGroup_mc", "StealthMeter_mc"}, {"BottomCenterGroup_mc", "CritMeter_mc"}};
    for (const auto& [group, name] : kMeters) {
        Value parent, clip;
        if (root.GetMember(group, &parent) && parent.IsDisplayObject() && Boolean(parent, "visible") && parent.GetMember(name, &clip) &&
            clip.IsDisplayObject() && Boolean(clip, "visible") && Number(clip, "alpha", 1) * Number(parent, "alpha", 1) > 0)
            return true;
    }
    return false;
}

bool PowerArmorCompass(Value& compass)
{
    const auto menu = menurefs::Get("PowerArmorHUDMenu");
    return menu && menu->OnStack() && menu->menuObj.IsObject() &&
        menu->menuObj.GetMember("CompassWidget_mc", &compass) && compass.IsDisplayObject();
}

hudrules::ExperienceTimer experienceTimer;
hudrules::GameExperience gameExperience;
hudrules::ExperienceTimer gameExperienceTimer;

// A game gain that arrives while a provider's plays is that same gain, so it is dropped.
std::optional<fusionui::screens::hud::Experience> ExperienceNow(const std::optional<FUSIONHUD_Experience>& xp, float delta)
{
    namespace hud = fusionui::screens::hud;
    using Family = fusionui::modern::theme::Family;
    const auto family = style::Family();
    const bool starfield = family == Family::Starfield, skyrim = family == Family::Skyrim;
    // Only the fo76 style's level-up shows a Vault Boy; FO4's XPMeter_mc has none.
    const bool movie = family == Family::Fallout76;
    const float seconds = starfield ? hud::kStarfieldExperienceSeconds : skyrim ? hud::kSkyrimExperienceSeconds : hudrules::kExperienceSeconds;
    const float levelUpSeconds = starfield ? hud::kStarfieldLevelUpSeconds : skyrim ? hud::kSkyrimLevelUpSeconds :
                                 movie ? hud::kLevelUpMovieSeconds : hudrules::kLevelUpSeconds;
    // FO4's meter rolls the bar old -> new XP through each level; Skyrim and Starfield time their own.
    const bool rolls = !starfield && !skyrim;
    const auto withMovie = [&](std::optional<hud::Experience> shown) {
        if (shown && movie) shown->levelUp = hudrules::LevelUpShowing(*shown, hud::kLevelUpMovieSeconds);
        if (shown && shown->levelUp) shown->movie = movie;
        return shown;
    };
    static std::uint32_t skipped{};
    std::optional<hudrules::ExperienceChange> game;
    if (experienceEnabled) {
        PlayerExperience sampled;
        {
            std::scoped_lock lock(experienceMutex);
            sampled = playerExperience;
        }
        if (sampled.level >= 1) game = gameExperience.Update(sampled.xp, sampled.base, sampled.bump);
    }
    if (xp) {
        if (game) skipped = game->sequence;
        return withMovie(experienceTimer.Advance(hudrules::ExperienceChange{xp->startLevel, xp->endLevel, xp->addedXP,
                                                                            xp->percentStart, xp->percentEnd, xp->sequence},
                                                 delta, seconds, levelUpSeconds, rolls));
    }
    if (!game || game->sequence == skipped) return std::nullopt;
    return withMovie(gameExperienceTimer.Advance(game, delta, seconds, levelUpSeconds, rolls));
}
std::pair<std::string, std::string> CurrentPlace(RE::PlayerCharacter& player, bool fo76)
{
    std::string name, icon;
    for (auto* location = player.GetCurrentLocation(); location && (name.empty() || icon.empty()); location = location->parentLoc) {
        if (name.empty()) name = RE::TESFullName::GetFullName(*location);
        const auto marker = location->worldLocMarker.get();
        if (const auto* data = marker ? marker->GetMapMarkerData() : nullptr; data && icon.empty())
            icon = hudrules::MapIconKey(hudrules::MapSymbol(data->type.underlying()), fo76, "", [](std::string_view key) { return fusionui::icons::HasArt(key); });
    }
    if (name.empty())
        if (auto* cell = player.GetParentCell()) {
            if (cell->IsInterior()) name = RE::TESFullName::GetFullName(*cell);
            else if (cell->worldSpace) name = RE::TESFullName::GetFullName(*cell->worldSpace);
        }
    return {name, icon.empty() ? "compass.location" : icon};
}

// The New Vegas / Fallout 3 bar goes on past the game's compass view on its right.
bool ClassicCompass()
{
    using Family = fusionui::modern::theme::Family;
    return healthEnabled && (style::Family() == Family::NewVegas || style::Family() == Family::Fallout3);
}

fusionui::screens::hud::Compass BuildCompass(const hudcapture::Capture& capture, const fusionui::screens::hud::Enemy* target)
{
    fusionui::screens::hud::Compass compass;
    const bool fo76 = InAppalachia();
    float view{};
    if (auto* player = RE::PlayerCharacter::GetSingleton()) {
        float north{};
        {
            std::scoped_lock lock(trackMutex);
            compass.dial = compassDial;
            north = compassNorth;
        }
        // FO4's compass and its own markers face the camera, which a third-person player need not face (a free camera
        // orbits the body), and its letters turn by the cell's north rotation as well.
        const auto degrees = [](float radians) { return std::fmod(std::fmod(radians * 180.0F / std::numbers::pi_v<float>, 360.0F) + 360.0F, 360.0F); };
        const float yaw = ViewYaw(*player);
        view = degrees(yaw);
        compass.heading = degrees(yaw + north);
        if (style::Family() == fusionui::modern::theme::Family::Starfield) {
            std::scoped_lock lock(placeMutex);
            std::tie(compass.place, compass.placeIcon) = currentPlace;
        }
    }
    const bool advanced = AdvancedCompass();
    const bool enemyDistance = advanced && compassEnemyDistance, enemyNames = advanced && compassEnemyNames,
               enemyLevels = advanced && compassEnemyLevels;
    const auto friendly = [](bool own, ImU32 color) { return own ? color : fusionui::uicolors::Color(fusionui::uicolors::Role::Friendly, color); };
    const hudrules::RelationColors relationColors{friendly(compassTeamOwn, compassTeamColor), friendly(compassAllyOwn, compassAllyColor), compassNeutralColor};
    std::vector<int> heights;
    const double largest = LargestLocationMarker();
    const double radius = capture.compassRadius > 0 ? capture.compassRadius : hudrules::kCompassHalfWidth;
    const double rightEnd = ClassicCompass() && !compass.dial
        ? double(fusionui::core::hud::styles::kClassicCompassRightDegrees) / fusionui::screens::hud::kCompassHalfView : 1.0;
    static double loggedRadius{};
    if (std::exchange(loggedRadius, radius) != radius) spdlog::info("status HUD: compass radius {}", radius);
    for (const auto& marker : capture.markers)
        if (auto row = hudrules::CompassMarker(marker.label, marker.name, marker.x, marker.undiscovered, marker.distance, advanced,
                                               radius, enemyDistance, distanceUnits, rightEnd)) {
            if (row->isLocation && !marker.mapSymbol.empty())
                row->icon = hudrules::LocationIconKey(marker.mapSymbol, fo76, marker.undiscovered, row->icon,
                                                      [](std::string_view key) { return fusionui::icons::HasArt(key); });
            if (row->isLocation && marker.iconHeight > 0 && largest > 0)
                row->scale = hudrules::LocationMarkerScale(marker.iconHeight, largest);
            if (row->isLocation) row->alpha = static_cast<float>(std::clamp(marker.iconAlpha, 0.0, 1.0));
            if (row->isLocation && !marker.locationName.empty()) {
                row->title = marker.locationName;
                row->distance = marker.distance;
            }
            if (marker.mapSymbol == "fo4_PowerArmor")
                hudrules::PowerArmorMarker(*row, marker.distance, fo76, [](std::string_view key) { return fusionui::icons::HasArt(key); },
                                           distanceUnits);
            // A compass label is only ever a distance; a height arrow stays beside a title that is left.
            if (!compassShowDistances) row->label.clear();
            row->height = marker.height;
            row->mainQuest = marker.mainQuest;
            row->pet = marker.pet;
            if (advanced) row->color = hudrules::RelationColor(marker.name, relationColors);
            if (advanced && (!marker.questText.empty() || marker.questCount > 1))
                row->title = hudrules::QuestLabel(marker.questText, marker.questCount);
            if ((enemyNames || enemyLevels) && row->hostile) {
                if (marker.label == "EnemyTargeted" && target) {
                    row->title = hudrules::CompassTitle(target->name, enemyLevels ? target->level : -1, enemyNames);
                    row->titleStars = target->stars > 0 ? target->stars : target->legendary ? 1 : 0;
                } else
                    row->title = hudrules::CompassTitle(marker.actorName, enemyLevels ? marker.actorLevel : -1, enemyNames);
            } else if (enemyNames && (marker.name == "B21:Team" || marker.name == "B21:Ally" || marker.name == "B21:Neutral")) {
                row->title = hudrules::CompassTitle(marker.actorName, -1);
            }
            heights.push_back(hudrules::HeightSign(marker.relativeHeight));
            compass.markers.push_back(std::move(*row));
        }
    if (const auto* player = RE::PlayerCharacter::GetSingleton())
        for (const auto& point : pull::CompassPoints()) {
            const auto& at = player->data.location;
            if (auto row = hudrules::PointMarker(point.x - at.x, point.y - at.y, point.z - at.z, view, point.icon, point.label, fo76,
                                                 [](std::string_view key) { return fusionui::icons::HasArt(key); }, distanceUnits, rightEnd)) {
                if (!compassShowDistances) row->label.clear();
                heights.push_back(0);
                compass.markers.push_back(std::move(*row));
            }
        }
    if (advanced) hudrules::ApplyHeightArrows(compass.markers, heights, compassHeightArrows);
    // Every style draws markers in list order: locations first, so enemy, ally, neutral and quest markers sit over them.
    std::ranges::stable_partition(compass.markers, [](const auto& marker) { return marker.isLocation; });
    compass.chevrons = compassChevrons;
    compass.locationIcons = locationIcons;
    return compass;
}

bool PromptCrime();
RE::NiPointer<RE::TESObjectREFR> ActivatePick();
std::vector<fusionui::screens::hud::RolloverHint> RolloverExtras();

// UI thread.
bool crosshairBusy{};

// UI thread.
std::pair<hudrules::Counter, hudrules::Counter> AmmoCounters(const hudcapture::Capture& capture)
{
    std::pair<hudrules::Counter, hudrules::Counter> guns;
    if (ammoDrawn) guns.first = hudrules::Ammo(capture.ammoClip, capture.ammoReserve);
    std::scoped_lock lock(weaponIconMutex);
    if (leftGun) hudrules::AddLeftGun(guns.first, guns.second, *leftGun);
    return guns;
}

// JohnnyGuitar's SetDisablePlayerControlsHUDVisibilityFlags while DisablePlayerControls holds movement; -1 otherwise.
std::int32_t DisabledControlsHudFlags()
{
    const auto* input = RE::BSInputEnableManager::GetSingleton();
    if (!input) return -1;
    const auto flags = fusionframework::input::ReadFlags(*input);
    if ((flags.user | flags.forcedUser) & std::to_underlying(RE::UserEvents::USER_EVENT_FLAG::kMovement)) return -1;
    return fnvui::data::DisabledControlsHudFlags();
}

void ApplyContextual(fusionui::screens::hud::Frame& frame, const hudcapture::Capture& capture, float delta)
{
    static contextual::Visibility visibility;
    static contextual::Sample before;
    contextual::Settings settings;
    {
        std::scoped_lock lock(contextualMutex);
        settings = contextualSettings;
    }
    contextual::Sample now;
    now.hp = frame.health.hp;
    now.rads = frame.health.rads;
    now.ap = frame.right.ap;
    now.hpFull = hpFull;
    now.apFull = apFull;
    now.weaponDrawn = weaponOut;
    now.weapon = equippedWeaponId;
    std::tie(now.ammo, now.leftAmmo) = AmmoCounters(capture);
    now.condition = durability;
    now.leftCondition = leftDurability;
    now.grenades = explosiveCount;
    now.hunger = hunger;
    now.thirst = thirst;
    now.feral = feral;
    now.sleep = sleepLevel;
    now.hygiene = hygiene;
    now.temperature = fusionhud::readouts::Warmth(bodyTemperature);
    now.tired = fusionui::screens::hud::SleepStrain(sleepLevel) != fusionui::screens::hud::Strain::None;
    if (const auto weight = CarryWeightShown()) {
        now.carried = static_cast<int>(std::lround(weight->carried));
        now.heavy = fusionui::screens::hud::CarryStrain(weight->carried, weight->maximum, weight->warning) != fusionui::screens::hud::Strain::None;
    }
    if (frame.magicka) {
        now.magicka = frame.magicka->fill;
        now.magickaFull = contextual::MeterFull(frame.magicka->fill * 100, 100);
    }
    now.effects = contextual::kSeed;
    for (const auto& effect : frame.right.effects)
        now.effects = contextual::Mix(now.effects, std::format("{}{}{}", effect.icon, effect.negative ? '-' : '+', effect.count));
    now.quests = contextual::kSeed;
    for (const auto& quest : frame.quests) {
        now.quests = contextual::Mix(now.quests, quest.title);
        for (const auto& objective : quest.objectives)
            now.quests = contextual::Mix(contextual::Mix(now.quests, objective.text), objective.state == fusionui::screens::hud::ObjectiveState::Open ? "" : "done");
    }
    now.hints = buttonbar::HintSignature();
    now.experience = frame.xp.has_value();
    now.crosshairBusy = crosshairBusy;
    now.reloading = playerReloading;
    now.attacking = playerAttacking;
    now.sprinting = playerSprinting;
    now.inCombat = playerInCombat;
    const auto& alpha = visibility.Advance(settings, contextual::Compare(before, now, settings), delta);
    before = now;
    frame.fades = hudrules::ElementFades(frame.fades, style::Fo4(), settings.enabled, alpha);
    if (frame.magicka && settings.enabled) frame.magicka->alpha = 1;
    crosshairAlpha = alpha[contextual::Index(contextual::Element::Crosshair)];
    carryWeightAlpha = alpha[contextual::Index(contextual::Element::CarryWeight)];
    if (const auto flags = DisabledControlsHudFlags(); flags >= 0) {
        frame.fades = fnvui::core::DisabledControlsFades(frame.fades, flags);
        if (!fnvui::core::Keeps(flags, fnvui::core::kReticle)) crosshairAlpha = 0;
    }
    // Menus, the Pip-Boy and workshop mode keep their hints. The Pip-Boy (arm and Quick-Boy) does not raise menuMode.
    const auto* ui = RE::UI::GetSingleton();
    const bool menus = !ui || ui->menuMode > 0 || menurefs::IsOpen("PipboyMenu") || menurefs::IsOpen("WorkshopMenu");
    hintBarAlpha = menus ? 1.0F : alpha[contextual::Index(contextual::Element::HintBar)];
}

// The rollover as last drawn, for FO4's fade-out; empty while the item card or quick loot stands in for it.
std::optional<fusionui::screens::hud::Hold> fadingHold;

fusionui::screens::hud::Frame BuildFrame(const hudcapture::Capture& capture, const Value& root, float holdProgress, float delta,
                                   std::optional<fusionui::screens::hud::Experience> xp, std::optional<overlay::WorldPoint>& enemyWorld)
{
    namespace hud = fusionui::screens::hud;
    const auto fraction = [](float value) { return std::isfinite(value) ? std::clamp(value, 0.0F, 1.0F) : 0.0F; };
    hud::Frame frame;
    frame.alpha = static_cast<float>(Number(root, "alpha", 1));
    const bool armored = RE::PowerArmor::PlayerInPowerArmor();
    frame.powerArmor = armored && !powerArmorNormalHud;
    if (armored && powerArmorNormalHud && coreCharge >= 0) frame.fusionCore = hud::FusionCore{coreCharge, coreCount};
    const float hp = hpPercent;
    frame.health.hp = fraction(hp);
    frame.health.rads = fraction(radsPercent);
    frame.health.healing = fraction(healingPercent);
    frame.health.value = hudrules::PercentText(hp);
    frame.health.radiation = capture.radsShown;
    frame.health.radsGained = capture.radsShown ? hudrules::Digits(capture.radsText) : 0;
    frame.health.glow = fraction(glow);
    frame.health.segments = healthBarSegments;
    frame.health.flashOpacity = capture.hpFlashOpacity;
    frame.health.radsFlashOpacity = capture.radsFlashOpacity;
    {
        std::scoped_lock lock(dotMutex);
        frame.health.dots = playerDots;
    }
    const auto& fades = capture.fades;
    auto& right = frame.right;
    right.fatigue = fraction(fatiguePercent);
    right.ap = std::min(fraction(apPercent), 1 - right.fatigue);
    // FO4's own AP rule from the AP value; the stock widget's alpha did not follow a sprint drain.
    static hudrules::MeterFade apFade;
    float apShown = fades.ap;
    if (apPercent >= 0) {
        auto* settings = RE::GameSettingCollection::GetSingleton();
        const auto* display = settings ? settings->GetSetting("iHUDElementDisplayTime") : nullptr;
        const auto* rate = settings ? settings->GetSetting("fDefaultFadePerSecond") : nullptr;
        apShown = std::max(apShown, apFade.Advance(right.ap, delta, display ? static_cast<float>(display->GetInt()) / 1000 : 3.0F,
                                                   rate ? rate->GetFloat() / 100 : 2.0F));
    }
    frame.fades = {fades.hp, fades.rads, apShown, fades.ammo, fades.explosives, fades.effects, fades.enemy, fades.stealth, fades.crit};
    // Power armor's HUD mode keeps FO4's HP and weapon widgets hidden, so their fades read 0: shown in full instead.
    if (armored && powerArmorNormalHud) frame.fades.hp = frame.fades.ammo = frame.fades.explosives = 1;
    // VATS's queued shots; only while it is open, in case the stock meter keeps its last blocks after.
    if (menurefs::IsOpen("VATSMenu")) right.apCosts = capture.apCosts;
    right.flashOpacity = capture.apFlashOpacity;
    right.hunger = hunger;
    right.thirst = thirst;
    right.sleep = sleepLevel;
    right.hygiene = hygiene;
    right.readouts = NeedReadouts();
    right.feral = feral >= 0 ? fraction(feral) : -1.0F;
    {
        std::vector<hudrules::KeywordEffect> keyworded;
        std::scoped_lock lock(effectMutex);
        for (const auto& effect : effectIcons) keyworded.push_back({effect.icon, effect.negative, effect.remaining});
        right.effects = hudrules::Effects(effectStacks, keyworded, replacedEffectCategories, capture.effectFrames, capture.redEffects);
    }
    right.weaponIcon = "hud.condition";
    {
        std::scoped_lock lock(weaponIconMutex);
        right.condition = durability;
        right.leftCondition = leftDurability;
        right.conditionThreshold = conditionThreshold;
        right.leftConditionThreshold = leftConditionThreshold;
        right.conditionLabel = conditionLabel;
        right.conditionPercent = conditionPercent;
        right.conditionSwap = conditionSwap;
        right.conditionNewVegas = conditionNewVegas;
        right.weaponRuns = weaponRuns;
        right.weaponRunsGrid = weaponRunsGrid;
        right.conditionArt = conditionArt;
        right.equippedArt = equippedArt;
        right.leftConditionArt = leftConditionArt;
        right.explosiveRuns = explosiveRuns;
        right.ammoName = ammoName;
        right.explosiveName = explosiveName;
    }
    std::tie(right.ammo, right.leftAmmo) = AmmoCounters(capture);
    if (ammoDrawn) mwb::Apply(frame);
    if (const int count = explosiveCount; count > 0) {
        right.explosives = std::min(99, count);
        right.explosiveIcon = explosiveMine ? "hud.explosive.mine" : "hud.explosive.grenade";
    }
    right.overheat = capture.heat >= 0 ? fraction(capture.heat) : -1.0F;
    hudrules::HideForImmersion(right, {hideAmmo, hideGrenades, hideNeeds});
    const auto extra = pull::TrackerRows();
    for (const auto& [row, first] : extra) if (first) frame.quests.push_back(row);
    {
        std::scoped_lock lock(questMutex);
        for (const auto& row : hudrules::Quests(std::nullopt, questRows, questDetails)) frame.quests.push_back(row);
    }
    for (const auto& [row, first] : extra) if (!first) frame.quests.push_back(row);
    // Held once the player stands up: the mode moves on while the meter still fades out with its last caption.
    static auto stealthLevel = hud::StealthLevel::Hidden;
    static REL::Relocation<std::int32_t*> sneakMode{ids::Stealth::LastKnownSneakMode};
    if (auto* player = RE::PlayerCharacter::GetSingleton(); player && player->IsSneaking())
        stealthLevel = static_cast<hud::StealthLevel>(std::clamp(*sneakMode, 0, 3));
    if (capture.stealthShown) frame.stealth = hud::Stealth{capture.stealthText, stealthLevel, capture.stealthSpread};
    const bool floatingBars = nameplates::Any();
    {
        std::scoped_lock lock(combatMutex);
        if (capture.enemyShown && !floatingBars) {
            const int stars = hudrules::EnemyStars(combatMeters.enemyRank, capture.enemyLegendary);
            int encounter = hudrules::EncounterLevel(combatMeters.enemyLevel, playerLevel, combatMeters.enemyBoss,
                                                     capture.enemySkull);
            hud::Enemy enemy{.name = capture.enemyName, .level = combatMeters.enemyLevel, .stars = stars, .legendary = stars > 0,
                             .health = fraction(capture.enemyPercent),
                             .preview = capture.enemyPreview >= 0 && menurefs::IsOpen("VATSMenu") ? fraction(capture.enemyPreview) : -1.0F,
                             .hostile = combatMeters.enemyHostile};
            enemy.vehicle = combatMeters.enemyVehicle;
            enemyWorld = combatMeters.enemyWorld;
            static hudrules::HealthTrail enemyTrail;
            static std::uint32_t trailEnemy{};
            if (std::exchange(trailEnemy, combatMeters.enemyId) != combatMeters.enemyId) enemyTrail = {};
            const double seconds = std::chrono::duration<double>(Clock::now().time_since_epoch()).count();
            enemyTrail.Sample(enemy.health, seconds);
            enemy.trail = enemyTrail.At(seconds);
            if (const auto target = nameplates::CurrentTarget(); target && target->id == combatMeters.enemyId) {
                encounter = std::max(encounter, target->encounter);
                enemy.hostile = target->standing == nameplates::Standing::Enemy;
                enemy.color = target->color;
                if (target->expanded) {
                    enemy.healthText = target->healthText;
                    enemy.resistances = target->resistances;
                    enemy.weapon = target->weapon;
                }
            }
            {
                std::scoped_lock lock(dotMutex);
                if (targetDotsId == combatMeters.enemyId) enemy.dots = targetDots;
            }
            enemy.skull = encounter > 0;
            enemy.boss = hudrules::ShowBossMark(combatMeters.enemyBoss, enemy.hostile);
            if (enemy.skull) enemy.skullIcon = std::string(hud::EncounterIcon(hud::EncounterType::Skull, encounter));
            frame.enemy = std::move(enemy);
        }
        frame.health.vehicle = combatMeters.playerVehicle;
        for (const auto& row : combatMeters.encounters)
            frame.encounters.push_back(hud::Encounter{.name = row.name, .health = fraction(row.health)});
    }
    // Outside combatMutex: the compass calls into providers.
    frame.compass = BuildCompass(capture, frame.enemy ? &*frame.enemy : nullptr);
    if (capture.critShown)
        frame.crit = hud::Crit{.fill = fraction(capture.critFill), .banks = hudrules::CritBanks(capture.critStars),
                               .maxBanks = static_cast<int>(capture.critStars.size()), .flashOpacity = capture.critFlashOpacity};
    frame.xp = std::move(xp);
    frame.magicka = magicka::FrameBar(delta);
    frame.insideArea = insideArea;
    // The compass clip's roll on / out runs from the change; past both (2 s covers rollOn's 49 frames) it is settled.
    static bool wasInside{};
    static float areaAge{-1.0F};
    if (frame.insideArea != wasInside) {
        wasInside = frame.insideArea;
        areaAge = 0.0F;
    } else if (areaAge >= 0.0F) {
        areaAge = areaAge + delta > 2.0F ? -1.0F : areaAge + delta;
    }
    frame.areaAge = areaAge;
    // FO4 fades its rollover out after the crosshair leaves, with the buttons cleared: the fade keeps the prompt as it was
    // last drawn instead of a bare name.
    if ((holdProgress >= 0 || capture.fades.rollover > 0) && capture.rolloverName.find_first_not_of(' ') != std::string::npos) {
        const auto title = itemsorter::Of(nullptr, pull::LabelOf(capture.rolloverName).text).name;
        const bool sameText = fadingHold && fadingHold->title == title && fadingHold->action == capture.holdAction;
        if (holdProgress < 0 && !hudrules::PromptLive(capture.rolloverUp, static_cast<bool>(ActivatePick()), sameText)) {
            frame.hold = fadingHold;
            if (frame.hold) frame.hold->progress = -1;
        }
        else {
            frame.hold = hud::Hold{.title = title, .action = capture.holdAction, .key = capture.holdKey, .progress = holdProgress,
                                   .secondKey = capture.secondKey, .secondAction = capture.secondAction, .crime = PromptCrime(),
                                   .pad = capture.holdPad, .secondPad = capture.secondPad};
            if (!capture.holdAction.empty() || !capture.secondAction.empty()) frame.hold->extra = RolloverExtras();
            fadingHold = frame.hold;
        }
    } else fadingHold.reset();
    if (frame.hold && (conversationMode || menurefs::IsOpen("DialogueMenu"))) frame.hold->extra.clear();
    ApplyContextual(frame, capture, delta);
    return frame;
}

// The hold prompt, the item card and quick loot each ask; one Paint reads them once. UI thread.
struct Rollover {
    std::optional<RE::NiPointer<RE::TESObjectREFR>> pick;
    std::optional<bool> crime, promptCrime;
    std::optional<std::vector<fusionui::screens::hud::RolloverHint>> extras;
} rollover;

std::vector<fusionui::screens::hud::RolloverHint> RolloverExtras()
{
    if (conversationMode || menurefs::IsOpen("DialogueMenu")) return {};
    if (rollover.extras) return *rollover.extras;
    const auto pick = ActivatePick();
    auto hints = pull::RolloverHints(pick.get());
    if (auto hint = aiduse::Hint(pick.get())) hints.insert(hints.begin(), std::move(*hint));
    return *(rollover.extras = std::move(hints));
}

void TakeActivateTarget()
{
    if (rollover.pick) return;
    std::scoped_lock lock(trackMutex);
    rollover.pick = activateTarget.pick.get();
    rollover.crime = activateTarget.crime;
}

RE::NiPointer<RE::TESObjectREFR> ActivatePick()
{
    TakeActivateTarget();
    return *rollover.pick;
}

bool CrimeToActivate()
{
    TakeActivateTarget();
    return *rollover.crime;
}

bool PromptCrime() { return rollover.promptCrime ? *rollover.promptCrime : CrimeToActivate(); }

void StockMessages(const hudcapture::Notices& stock, float delta, bool frameShown, overlay::Extras& extras, Leases& leases)
{
    namespace hud = fusionui::screens::hud;
    if (!stock.messagesFound) return;
    hud::Messages list;
    if (auto prompt = buttonbar::SavePrompt(); !prompt.empty()) list.messages.push_back({std::move(prompt), false, 1.0F});
    // FO4's rows hold at 0.85 (HUDMessageItemInternal_mc).
    if (stock.groupAlpha > 0)
        for (const auto& row : messagefeed::Step(delta))
            list.messages.push_back({messages::Caption(itemsorter::Of(nullptr, row.message.text).name, row.message.count), row.message.radio,
                                     0.85F * row.Alpha() * stock.groupAlpha});
    // Those FO4's list already had when Fusion HUD's took over.
    for (const auto& row : stock.messages) list.messages.push_back({itemsorter::Of(nullptr, row.text).name, row.radio, row.alpha});
    leases.messages = true;
    if (stock.objectivesFound && notices::NativeObjectives(true, objectivePopups, frameShown)) {
        for (const auto& row : stock.objectives) list.objectives.push_back({row.text, row.completed, row.alpha});
        leases.objectives = true;
    }
    if (!list.messages.empty() || !list.objectives.empty()) extras.messages = std::move(list);
}

// FO4's tutorial / help line (HUDTutorialText). While the native HUD draws it, the line is taken before the movie gets
// it, so FO4's bracketed box never opens: leasing the stock clip's children still let it show.
namespace tutorial {
// HUDTutorialText, the same on OG 1.10.163 and AE 1.11.x: its line, whether it has one, whether that changed, and the
// spin lock UpdateDisplayObject reads them under.
constexpr std::size_t kText = 0x100, kHas = 0x108, kChanged = 0x110, kLock = 0x118;
constexpr float kFade = 0.25F;
REL::Relocation<void (*)(void*)> originalUpdate;
std::atomic_bool found{}, owned{};  // found: BuildExtras read the stock clip; owned: the native popup draws the line
std::mutex mutex;
std::string text, last;
int head{};
Clock::time_point since{};
bool taken{};

void Update(void* self)
{
    auto* base = static_cast<std::byte*>(self);
    auto& has = *reinterpret_cast<bool*>(base + kHas);
    auto& changed = *reinterpret_cast<bool*>(base + kChanged);
    bool closeStock = false;
    {
        RE::BSAutoLock lock(*reinterpret_cast<RE::BSSpinLock*>(base + kLock));
        const std::lock_guard guard(mutex);
        if (static bool live = false; !std::exchange(live, true)) spdlog::info("status HUD: tutorial hook live");
        if (changed)
            spdlog::info("status HUD: tutorial event: has={} owned={} text='{}'", *reinterpret_cast<bool*>(base + kHas), owned.load(),
                         *reinterpret_cast<bool*>(base + kHas) ? reinterpret_cast<RE::BSFixedString*>(base + kText)->c_str() : "");
        if (owned) {
            // Taking over also adopts the line already current: one set while the native HUD was not drawing (a level-up's,
            // under its menus, or a frame the overlay skipped) went to the stock widget.
            if (std::exchange(changed, false) || !taken) {
                std::string now;
                if (has) now = messagebox::CleanBody(messagebox::TextFromHtml(reinterpret_cast<RE::BSFixedString*>(base + kText)->c_str()));
                // TutorialText.SetText picks one of its three Vault Boy heads at random.
                if (!now.empty()) last = now, head = std::rand() % 3;
                if (now != text) {
                    if (!now.empty()) spdlog::info("status HUD: tutorial line drawn natively: {}", now);
                    text = std::move(now), since = Clock::now();
                }
                // FO4's box for that line is already open, and the lease did not hide it in the fo76 style: one call
                // with no line has the original close it (DisableWidgetDisplay); the line is restored after, for a
                // hand-back.
                if (!taken && has) closeStock = true, has = false, changed = true;
                taken = true;
            }
        } else if (std::exchange(taken, false)) {
            changed = true;
            text.clear();
        }
    }
    originalUpdate(self);
    if (closeStock) {
        RE::BSAutoLock lock(*reinterpret_cast<RE::BSSpinLock*>(base + kLock));
        if (!changed) has = true;  // unless a new line arrived meanwhile
    }
}

std::optional<fusionui::screens::hud::Tutorial> Current()
{
    const std::lock_guard guard(mutex);
    const float t = std::chrono::duration<float>(Clock::now() - since).count();
    if (!text.empty()) return fusionui::screens::hud::Tutorial{text, head, std::min(1.0F, t / kFade)};
    if (!last.empty() && t < kFade) return fusionui::screens::hud::Tutorial{last, head, 1.0F - t / kFade};
    return std::nullopt;
}

// The level-up's "Hold [Tab] to open Perk chart." (sLevelUpPromptText) is no tutorial line: it is a request to FO4's
// PromptMenu, its own movie, so the hook above never sees it. While the native HUD draws the tutorial popup, the popup
// shows the panel's line and the panel fades out; the menu stays open, so the held key still opens the chart.
std::string prompt;  // the panel's line, read each HUD frame

void SyncPromptMenu(bool hide)
{
    prompt.clear();
    const auto menu = menurefs::Get("PromptMenu");
    Value panel, holder, field;
    if (!menu || !menu->OnStack() || !menu->menuObj.IsObject() || !menu->menuObj.GetMember("PromptMenuPanel_mc", &panel) ||
        !panel.IsDisplayObject())
        return;
    if (const double alpha = hide ? 0.0 : 1.0; Number(panel, "alpha", 1.0) != alpha) panel.SetMember("alpha", Value{alpha});
    // FO4 hides the panel under the menus PromptMenu lists (the Pip-Boy, containers, dialogue); its line stays in the field.
    if (!menu->menuCanBeVisible) return;
    if (panel.GetMember("MessageHolder_mc", &holder) && Boolean(holder, "visible") && holder.GetMember("textField", &field) &&
        field.IsDisplayObject())
        if (Value line; field.GetMember("htmlText", &line) && line.IsString()) prompt = messagebox::CleanBody(messagebox::TextFromHtml(line.GetString()));
}
}

bool itemPromptUp{};
std::string itemPromptName, itemPromptAction;

overlay::Extras BuildExtras(Value& root, float delta, bool holding, bool frameShown, bool riding, pull::Overlays& overlays, Leases& leases)
{
    namespace hud = fusionui::screens::hud;
    overlay::Extras extras;
    extras.alpha = static_cast<float>(Number(root, "alpha", 1));
    extras.nameplates = true;
    extras.team = true;
    extras.revive = std::exchange(overlays.revive, std::nullopt);
    extras.prompts = std::exchange(overlays.prompts, std::nullopt);
    const auto stock = hudcapture::ReadExtras(root, leases.found);
    static float explosiveAge{}, pulseAge{};
    explosiveAge = stock.explosives && !stock.explosives->empty() ? explosiveAge + delta : 0.0F;
    pulseAge = std::fmod(pulseAge + delta, 60.0F);
    auto weaponKind = [] {
        std::scoped_lock lock(crosshairMutex);
        return weaponReticle;
    }();
    const int set = crosshairSet;
    // FO4's holstered ticks belong to its crosshairs, so they follow the set, not the HUD style.
    const bool fo4Crosshair = fusionui::core::hud::CrosshairPack(static_cast<fusionui::core::hud::CrosshairSet>(set),
                                                                 fusionui::modern::theme::FamilyPack(style::Family())) == "fo4";
    crosshairBusy = false;
    // Riding with no gun in hand (a car, which draws its own reticle) FO4's crosshair stays hidden and none is drawn; a
    // vertibird's door gun keeps one.
    leases.crosshair = crosshairEnabled && stock.crosshairState && riding && !weaponOut;
    if (crosshairEnabled && stock.crosshairState && !leases.crosshair)
        if (const auto reticle = hudrules::ReticleFor(*stock.crosshairState)) {
            using Camera = hudrules::CameraCrosshair;
            const auto camera = static_cast<Camera>(firstPersonCamera ? crosshairFirstPerson.load() : crosshairThirdPerson.load());
            const auto shown = camera == Camera::Hidden ? hud::Reticle::None
                                                        : hudrules::ShownReticle(*reticle, weaponOut, alwaysDot, fo4Crosshair,
                                                                                 hideHolsteredDot || camera == Camera::Drawn, hideCrosshair, hideDot);
            extras.crosshair = hud::Crosshair{shown, hudrules::CrosshairSpread(stock.crosshairRadius, stock.crosshairScale),
                                              crosshairHostile};
            extras.crosshair->weapon = std::move(weaponKind);
            extras.crosshair->hitStyle = hitMarkerStyle;
            extras.crosshair->set = set;
            const auto ages = hits::Ages(killMarkers);
            extras.crosshair->strikeAge = ages.hit;
            extras.crosshair->killAge = ages.kill;
            extras.crosshair->critAge = ages.crit;
            extras.crosshair->heavy = ages.heavy;
            extras.crosshair->critical = ages.critical;
            leases.crosshair = true;
            crosshairBusy = *reticle == hud::Reticle::Activate || *reticle == hud::Reticle::Command;
            extras.crosshairAlpha = frameShown ? crosshairAlpha.load() : 1.0F;
        }
    if (stock.explosives) {
        for (const auto& row : *stock.explosives)
            extras.explosives.push_back(hudrules::ExplosiveWarning(row.rotation, row.mine, row.car, 1.0F, explosiveAge));
        leases.explosives = true;
    }
    if (stock.floating) {
        // Switched off in play, FO4 hides its markers' holder and leaves the markers in it as they were.
        static const auto* setting = RE::GetINISetting("bShowFloatingQuestMarkers:GamePlay");
        const bool markersOn = !setting || setting->GetBinary();
        for (const auto& row : *stock.floating)
            if (const auto look = hudrules::FloatingMarker(row.name); markersOn && look && worldMarkersShown[hudrules::WorldMarkerGroup(look->type)]) {
                const bool quest = look->kind == hud::MarkerKind::Quest || look->kind == hud::MarkerKind::QuestMain;
                const auto questLook = hudrules::FloatingQuest(look->kind, row.actor, row.distance);
                extras.markers.push_back({{row.x, row.y, row.z},
                                          {{}, quest ? questLook.kind : look->kind, look->icon,
                                           quest && questLook.showLabel ? row.text : std::string{}, row.alpha, quest ? pulseAge : -1.0F,
                                           look->type, hudrules::DistanceLabel(row.distance, false, distanceUnits), row.hostile}});
            }
        leases.floating = true;
    }
    if (stock.quickLoot && hudrules::QuickLootHidden(quickLootHidden, quickloot::Mode())) {
        const auto* open = stock.quickLoot->hints.empty() ? nullptr : &stock.quickLoot->hints.front();
        extras.itemHover = hudrules::QuickLootPrompt(stock.quickLoot->title, open ? std::string_view{open->key} : std::string_view{},
                                                     open ? open->pad : hud::kNoPad);
        if (open) extras.itemHover->extra = RolloverExtras();
        leases.quickLoot = true;
    } else if (quickLootEnabled && stock.quickLoot) {
        hud::QuickLoot loot{.title = stock.quickLoot->title, .selected = -1,
                            .weight = hudrules::LootWeightText(stock.quickLoot->bracketed, carryWeight, maxCarryWeight)};
        loot.framed = stock.quickLoot->bracketed;
        loot.chilled = stock.quickLoot->chilled;
        for (const auto& row : stock.quickLoot->rows) {
            if (row.selected) loot.selected = static_cast<int>(loot.rows.size());
            const auto label = pull::LabelOf(row.text);
            const auto mark = itemmark::Merge(label.stars, label.unique, 0, false, row.legendary);
            // FO4's "more below" entry: the list's own "..." row, drawn bare (its count is 0).
            const bool more = label.text == "...";
            loot.rows.push_back({.text = label.text, .count = more ? 1 : row.count, .components = row.components, .favorite = row.favorite,
                                 .setBonus = row.setItem, .better = row.better, .quest = row.quest, .tagged = row.tagged,
                                 .stars = mark.stars, .condition = row.condition, .conditionThreshold = row.conditionThreshold,
                                 .weight = static_cast<float>(row.weight),
                                 .value = row.value >= 0 ? static_cast<int>(std::lround(row.value)) : -1,
                                 .tint = itemtint::OfGlyph(row.glyph), .unique = mark.unique});
            if (const auto icon = pull::IconFor(row.iconKey); icon && !icon->pending) loot.rows.back().runs = icon->runs;
            if (row.glyph >= 0) loot.rows.back().icon = hovercard::GlyphIcon(row.glyph);
            loot.rows.back().locked = row.locked;
            loot.rows.back().damage = row.damage;
            loot.rows.back().armor = row.armor;
            if (cardAmmo) loot.rows.back().ammo = row.ammo;
            loot.rows.back().ammoCount = row.ammoCount;
            loot.rows.back().favoriteKey = row.favoriteKey;
            loot.rows.back().radBadge = row.radBadge;
            if (row.selected) loot.cardRows = row.cardRows;
        }
        const auto lists = lists::Settings();
        for (std::size_t c = 0; c < loot.columns.size(); ++c) {
            const auto column = static_cast<std::size_t>(lists::Sort::Weight) + c;
            loot.columns[c] = lists.columns[column];
            loot.headings[c] = lists.names[column];
        }
        loot.dividers = lists.dividers;
        loot.iconScale = lists.iconScale;
        const bool noComponents = lists.quickLootComponents == "none";
        loot.components = lists.quickLootComponents == "inline" || noComponents ? hud::LootComponents::Inline
                          : lists.quickLootComponents == "selected"             ? hud::LootComponents::Selected
                                                                                : hud::LootComponents::Below;
        if (noComponents)
            for (auto& row : loot.rows) row.components.clear();
        loot.search = quickloot::SearchText();
        loot.searching = quickloot::Searching();
        for (const auto& hint : stock.quickLoot->hints) loot.hints.push_back({hint.key, hint.label, hint.pad});
        // Workbench activation uses QuickContainerWidget even when it has no inventory rows.
        if (!loot.hints.empty()) {
            for (const auto& extra : RolloverExtras()) {
                if (extra.progress >= 0 || std::ranges::any_of(loot.hints, [&](const auto& own) {
                        return (!extra.key.empty() && own.key == extra.key) ||
                               (extra.pad != hud::kNoPad && own.pad == extra.pad);
                    })) continue;
                loot.hints.push_back({extra.key, extra.action, extra.pad});
            }
        }
        loot.statsCard = quickLootStats;
        loot.pageRows = lists::Settings().quickLootRows;
        loot.fit = quickLootFit;
        if (loot.fit && !quickLootEmptyRow && loot.rows.empty() && !loot.searching && loot.search.empty()) {
            loot.framed = false;
            loot.weight.clear();
        }
        loot.valuePerWeight = cardValuePerWeight;
        // A faction's power armor frame is no crime to activate, yet taking from it is: the list's own mode says so.
        // With a prompt up the crosshair has left the list, which only fades out: the crime is that prompt's.
        const auto mode = static_cast<RE::QuickContainerMode>(quickloot::Mode());
        loot.crime = (!stock.hoverUp && CrimeToActivate()) || mode == RE::QuickContainerMode::kStealing ||
                     mode == RE::QuickContainerMode::kStealingPowerArmor;
        extras.quickLoot = std::move(loot);
        leases.quickLoot = true;
    } else if (auto hover = itemHoverDetails && stock.hoverUp && !holding ? hoveritem::Read() : std::nullopt) {
        const auto label = pull::LabelOf(stock.hoverName);
        auto& item = *hover;
        item.name = itemsorter::Of(nullptr, label.text).name;
        const auto mark = itemmark::Merge(label.stars, label.unique, item.stars, item.unique);
        item.stars = mark.stars;
        item.unique = mark.unique;
        item.tagged = stock.hoverTagged;
        if (item.condition < 0) item.condition = stock.hoverCondition;
        item.crime = PromptCrime();
        item.statsCard = itemHoverStats;
        item.valuePerWeight = cardValuePerWeight;
        if (!cardAmmo) item.ammo.clear();
        if (!lists::Settings().icons) {
            item.icon.clear();
            item.runs.clear();
        }
        if (stock.hoverHint) {
            item.key = stock.hoverHint->key;
            item.action = stock.hoverHint->label;
            item.pad = stock.hoverHint->pad;
        }
        if (stock.hoverSecondHint) {
            item.secondKey = stock.hoverSecondHint->key;
            item.secondAction = stock.hoverSecondHint->label;
            item.secondPad = stock.hoverSecondHint->pad;
        }
        if (stock.hoverHint || stock.hoverSecondHint) item.extra = RolloverExtras();
        extras.itemHover = std::move(item);
        leases.rollover = itemPromptUp = true;
        itemPromptName = stock.hoverName;
        itemPromptAction = stock.hoverHint ? stock.hoverHint->label : std::string{};
    } else {
        // FO4 fades its prompt out after the crosshair leaves the item; without this it shows as a bare name once the card is gone.
        // The crosshair can be on something that is no item before FO4 drops the item's prompt, so only a new text is a new prompt.
        const bool sameText = stock.hoverName == itemPromptName && (!stock.hoverHint || stock.hoverHint->label == itemPromptAction);
        itemPromptUp = itemPromptUp && stock.hoverShown && !holding && !(stock.hoverUp && !sameText);
        leases.rollover = itemPromptUp;
    }
    const auto stockNotices = hudcapture::ReadNotices(root);
    if (notificationsEnabled) StockMessages(stockNotices, delta, frameShown, extras, leases);
    else messagefeed::HandBack();
    stockQuestNotices = notificationsEnabled && stockNotices.questFound;
    if (notificationsEnabled && stockNotices.questFound) {
        const auto family = style::Family();
        auto current = questNotice.Current(noticePrefixes);
        if (current) providerWording.Dress(*current);
        questNotice.Advance(stockNotices.questType, itemsorter::Of(nullptr, stockNotices.questTitle).name, stockNotices.questShown, delta,
                            current ? hud::RewardLife(*current, family) : 0.0F);
        // A provider's quest notice (Tales) only lends its wording to FO4's, which keeps the engine's timeline (the one
        // its quest Vault Boy plays on); a provider's location notice replaces FO4's.
        if (overlays.reward && overlays.rewardNotice) {
            if (notices::QuestKind(overlays.reward->kind)) {
                providerWording.Remember(*overlays.reward);
                overlays.reward.reset();
            } else {
                questNotice.Drop();
            }
        }
        leases.rewardNotice = true;
    }
    if (locationEnabled && stockNotices.locationFound) {
        if (stockNotices.locationAlpha > 0 && !stockNotices.location.empty())
            extras.location = hud::LocationName{stockNotices.location, stockNotices.locationAlpha};
        leases.location = true;
    }
    const auto widgets = hudcapture::ReadWidgets(root);
    // In power armor these are part of the game's own right-side readout.
    const bool armored = RE::PowerArmor::PlayerInPowerArmor();
    if (widgets.fatigueFound && !armored) {
        if (widgets.fatigue > 0) extras.fatigue = hud::FatigueWarning{widgets.fatigue};
        leases.fatigue = true;
    }
    if (widgets.flashlightFound && !armored) {
        if (widgets.flashlight > 0) extras.flashlight = hud::Flashlight{widgets.flashlight};
        leases.flashlight = true;
    }
    if (stockWidgets && widgets.powerArmorFound) {
        if (widgets.powerArmor > 0 && !widgets.powerArmorText.empty())
            extras.powerArmorWarning = hud::PowerArmorWarning{widgets.powerArmorText, widgets.powerArmor};
        leases.powerArmorWarning = true;
    }
    {
        static hudrules::LimbFigureHide limbFigure;
        leases.limbFigure = limbFigure.Advance(crippledLimbs, delta, limbFigureSeconds);
    }
    if (notificationsEnabled && widgets.tutorialFound) {
        extras.tutorial = tutorial::Current();
        if (!extras.tutorial && !tutorial::prompt.empty()) extras.tutorial = fusionui::screens::hud::Tutorial{tutorial::prompt, 0, 1.0F};
        leases.tutorial = true;
        tutorial::found = true;
    }
    if (subtitlesEnabled && stockNotices.subtitlesFound) {
        extras.subtitle = notices::NativeSubtitle(stockNotices.subtitleSpeaker, stockNotices.subtitleText, stockNotices.subtitleAlpha,
                                                  generalSubtitles, dialogueSubtitles);
        leases.subtitles = true;
    }
    // Laid out even between movies, so a new one never starts a frame in FO4's place.
    extras.vaultBoy = notificationsEnabled;
    extras.vaultBoyPlaying = notificationsEnabled && VaultBoyPlaying(root);
    const bool stockReward = !overlays.reward;
    if (overlays.reward) {
        extras.reward = std::move(overlays.reward);
        leases.rewardNotice = leases.rewardNotice || overlays.rewardNotice;
    } else if (notificationsEnabled) {
        // shortcut: FO4's quest notice waits out a provider's item banner unseen; fine while Tales queues its own.
        extras.reward = questNotice.Current(noticePrefixes);
        if (extras.reward) providerWording.Dress(*extras.reward);
    }
    const bool hadReward = extras.reward.has_value();
    const float life = hadReward ? hud::RewardLife(*extras.reward, style::Family()) : 0.0F;
    if (hadReward && stockReward && style::Fo4() && stockNotices.questFound) {
        if (stockNotices.questAlpha > 0) {
            extras.reward->age = std::min(extras.reward->age, life / 2);
            extras.reward->movieAlpha = stockNotices.questAlpha;
        } else {
            extras.reward.reset();
        }
    }
    extras.reward = moviePairing.Apply(std::move(extras.reward), notificationsEnabled ? QuestMovieAlpha(root) : 0.0F, life);
    if (hadReward && stockReward && !extras.reward) questNotice.Drop();
    extras.currency = std::move(overlays.currency);
    extras.challenge = std::move(overlays.challenge);
    extras.challengeDone = std::move(overlays.challengeDone);
    extras.reputation = std::move(overlays.reputation);
    extras.radio = std::move(overlays.radio);
    extras.casino = std::move(overlays.casino);
    extras.fanfare = std::move(overlays.fanfare);
    if (overlays.vats) {
        extras.vats = std::move(overlays.vats->first);
        for (const auto& point : overlays.vats->second) extras.vatsPoints.push_back({point.x, point.y, point.z});
    }
    return extras;
}

void Paint(RE::IMenu& menu, float delta = 0)
{
    rollover = {};
    tutorial::found = false;
    Value root;
    std::optional<fusionui::screens::hud::Frame> frame;
    std::optional<overlay::WorldPoint> enemyWorld;
    std::optional<overlay::Extras> extras;
    Leases leases;
    bool levelUpMovie = false;
    const auto* ui = RE::UI::GetSingleton();
    const auto* main = RE::Main::GetSingleton();
    if (ui && ui->menuMode > 0) damage::Clear();
    const double generation = Generation(menu.uiMovie.get(), root);
    Restore(hudLeases, generation);
    if (generation > 0) {
        auto& hudMenu = static_cast<RE::HUDMenu&>(menu);
        conversationMode = InHUDMode(hudMenu, "DialogueMode") || InHUDMode(hudMenu, "DialogueCameraMode");
        const bool enabled = loaded && menu.IsMenuDisplayEnabled();
        const bool stockShown = enabled && StockHUDShown(hudMenu, root);
        const bool inPlay = enabled && !stockShown && InPlay(hudMenu);
        // FO4's own FavoritesMenu hides the compass and keeps its meters up; the native wheel hides them both.
        const bool favorites = enabled && !stockShown && menurefs::IsOpen("FavoritesMenu");
        const bool shown = stockShown || ((inPlay || favorites) && StockMetersShowing(root));
        // A scope hides FO4's compass but keeps widgets such as its ammo count; the frame replaces those, the scope art stays.
        const bool scoped = enabled && !shown && InHUDMode(hudMenu, "ScopeMenu");
        const bool riding = Riding(hudMenu);
        const bool ridingCompass = riding && !menurefs::IsOpen("VertibirdMenu");
        const bool compassOff = CompassOff();
        const bool playing = main && ui && main->gameActive && !main->freezeTime && ui->menuMode == 0;
        const bool gameplay = shown && playing;
        // A scene or a HUD-hiding mod can take FO4's compass and meters away for good; a picked-up item's banner stands in
        // for a popup neither hides, so it plays there too.
        const bool itemPlays = (shown || inPlay) && playing;
        const std::string family{fusionui::modern::appearance::FamilyName(style::Family())};
        const FUSIONHUD_Tick tick{sizeof(FUSIONHUD_Tick), delta, gameplay, shown, experienceTimer.Done(), family.c_str()};
        auto overlays = pull::Advance(tick);
        bool featured = false;
        if (!overlays.reward) featured = (overlays.reward = pickups::Advance(delta, itemPlays)).has_value();
        overlays.reward = rewards::Advance(std::move(overlays.reward), featured ? itemPlays : gameplay, featured);
        if (auto popup = currency::AdvanceHUD(delta, gameplay)) overlays.currency = std::move(popup);
        if (enabled) {
            rollover.promptCrime = StockPromptCrime(hudMenu, root);
            // Workshop mode hides the compass, but each object built gains XP while it plays.
            auto xp = shown || menurefs::IsOpen("WorkshopMenu") ? ExperienceNow(overlays.xp, delta) : std::nullopt;
            levelUpMovie = xp && xp->movie;
            // Power armor's own overlays (the helmet's gauges and visor) stay the game's in every style; the frame replaces
            // FO4's HUD widgets round them.
            const bool powerArmor = RE::PowerArmor::PlayerInPowerArmor();
            if ((shown || scoped) && healthEnabled) {
                Value armorCompass;
                const bool armor = powerArmor && PowerArmorCompass(armorCompass);
                if (auto capture = hudcapture::Read(root, armor ? &armorCompass : nullptr, true, leases.found,
                                                    EngineCompassRadius(hudMenu, root))) {
                    capture->redEffects = RedEffects(hudMenu);
                    frame = BuildFrame(*capture, root, overlays.holdProgress, delta, std::exchange(xp, std::nullopt), enemyWorld);
                    if (scoped) {
                        const auto& stock = capture->fades;
                        frame->fades = hudrules::ScopeFades(frame->fades, {.hp = stock.hp, .rads = stock.rads, .ammo = stock.ammo,
                                                                           .explosives = stock.explosives, .effects = stock.effects,
                                                                           .enemy = stock.enemy, .stealth = stock.stealth, .crit = stock.crit});
                        // The Fallout 76 read-out's breath bar is this AP bar, so Contextual HUD must not fade it out in between.
                        if (style::Family() == fusionui::modern::theme::Family::Fallout76 && settings::Effective()->GetBool("Scope", "bEnabled", true)) {
                            std::scoped_lock lock(contextualMutex);
                            if (contextualSettings.modes[contextual::Index(contextual::Element::ActionPoints)] != contextual::Mode::Hidden) frame->fades.ap = 1;
                        }
                    }
                }
            }
            if (frame && riding) frame->fades = hudrules::RidingFades(frame->fades, ridingCompass);
            if (frame && (!stockShown || compassOff || InHUDMode(hudMenu, "VATS") || Sitting(hudMenu))) frame->fades.compass = 0;  // as FO4's
            std::optional<fusionui::screens::hud::Compass> compassLabels;
            if (stockShown && !frame && (AdvancedCompass() || CompassLocationNames()) && !compassOff && !Sitting(hudMenu) && !powerArmor && (!riding || ridingCompass))
                if (const auto capture = hudcapture::Read(root, nullptr, false, leases.found, EngineCompassRadius(hudMenu, root))) {
                    std::optional<fusionui::screens::hud::Enemy> target;
                    if (capture->enemyShown) {
                        std::scoped_lock lock(combatMutex);
                        const int stars = hudrules::EnemyStars(combatMeters.enemyRank, capture->enemyLegendary);
                        target = fusionui::screens::hud::Enemy{.name = capture->enemyName, .level = combatMeters.enemyLevel, .stars = stars};
                    }
                    compassLabels = BuildCompass(*capture, target ? &*target : nullptr);
                }
            const bool holding = frame && frame->hold && frame->hold->progress >= 0;
            if (shown) {
                extras = BuildExtras(root, delta, holding, frame.has_value(), riding, overlays, leases);
                if (!ExplosiveMode(hudMenu)) extras->explosives.clear();  // the stock clip stays leased, so its fade never shows
                extras->clock = clockwidget::Now();
                extras->clockHidden = InHUDMode(hudMenu, "VATS");
                if (!extras->clockHidden) extras->carryWeight = CarryWeightShown();
                extras->carryWeightAlpha = carryWeightAlpha;
                extras->deathTracker = deathtracker::Shown();
            }
            // The Pip-Boy's and dialogue's HUD modes hide the compass (so `shown` is false) but FO4 keeps its notification
            // group up over them: messages, the quest notice and its Vault Boy, tutorials, subtitles. Each part reads its
            // stock fade, so it draws only while FO4's would; the providers' toasts stay out (no overlays).
            else if ((notificationsEnabled || subtitlesEnabled) && (inPlay || scoped || NoticesOverMenu())) {
                pull::Overlays none;
                extras = BuildExtras(root, delta, false, false, false, none, leases);
                extras->messagesOnly = true;
                if (scoped) {
                    // The world pieces are not drawn here, and a scope keeps FO4's prompt, warnings and quest markers up.
                    leases.crosshair = leases.explosives = leases.floating = leases.quickLoot = leases.rollover = false;
                    extras->crosshair.reset();
                    extras->itemHover.reset();
                }
                if (inPlay) {
                    if (featured) extras->reward = std::move(overlays.reward);
                    extras->revive = std::move(overlays.revive);
                    extras->prompts = std::move(overlays.prompts);
                }
            }
            if (frame && frame->hold && !holding && extras && (extras->itemHover || leases.rollover)) {
                frame->hold.reset();
                fadingHold.reset();
            }
            if (extras && xp) extras->xp = std::move(xp);
            if (extras && compassLabels) extras->compassLabels = std::move(compassLabels);
            if (!extras && InHUDMode(hudMenu, "ScopeMenu")) {
                extras.emplace();
                extras->damageOnly = true;
            } else if (!extras && (overlays.revive || overlays.prompts)) {
                extras.emplace();
                extras->revive = std::move(overlays.revive);
                extras->prompts = std::move(overlays.prompts);
            }
        }
    }
    if (extras && edgeHitFlash) extras->edgeFlash = hits::EdgeFlash();
    if (const auto use = healPopup && extras ? heal::LastUse() : std::nullopt) {
        const auto age = static_cast<float>(std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count() - use->at);
        if (const float fade = heal::PopupAlpha(age); fade > 0) {
            auto name = use->name;
            for (auto& c : name)  // ASCII only: std::toupper follows a C locale another plugin may change
                if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
            extras->dpad = fusionui::screens::hud::DpadPopup{
                .label = std::vformat(fusionhud::i18n::Text("$FusionHUD_QuickKeyCount", "{} x {}"), std::make_format_args(name, use->left)), .alpha = fade};
        }
    }
    const bool shown = frame.has_value(), hold = shown && frame->hold, extrasShown = extras.has_value();
    const bool apShown = shown && frame->fades.ap > 0;
    if (!shown) hintBarAlpha = 1.0F;
    rollover = {};
    overlay::Publish(std::move(frame), std::move(extras), enemyWorld);
    const bool drawing = shown && overlay::Drawing(), extrasDrawing = extrasShown && overlay::ExtrasDrawing();
    mwb::Drawing(drawing && healthEnabled);
    hudReady = drawing;
    apDrawn = apShown;
    if (drawing) frameDrawn = true;
    tutorial::owned = tutorial::found && extrasDrawing;
    tutorial::SyncPromptMenu(tutorial::owned);
    // FO4's pause menu leaves the HUD in PauseMode a frame after menu mode ends; dropping readiness there sent Tales'
    // waiting featured items to FO4's Inspect instead of their banners.
    const bool covered = (ui && ui->menuMode > 0) || InHUDMode(static_cast<RE::HUDMenu&>(menu), "PauseMode");
    // Hidden in the layout editor, the banner's piece draws nothing: the popup is then FO4's to show.
    namespace fo4hud = fusionui::fo4::hud;
    const bool bannerDrawing = extrasDrawing && fo4hud::layout::Saved(fo4hud::layout::CurrentFamily())[fo4hud::LayoutId::Notifications].visible;
    rewardsShown = rewards::RewardsShown(rewardsShown, bannerDrawing, covered);
    pull::Drawing(drawing, extrasDrawing);
    if (!extrasDrawing) leases = {.found = std::move(leases.found)};
    messagesDrawn = leases.messages;
    // A conversation hides the native frame with the compass, but FO4 leaves its HP meter and survival icons up. Every
    // style but FO4's (which mirrors FO4's HUD) keeps them hidden.
    const bool talking = loaded && healthEnabled && !style::Fo4() && (conversationMode || menurefs::IsOpen("DialogueMenu"));
    leases.frame = drawing || talking;
    leases.powerArmor = RE::PowerArmor::PlayerInPowerArmor() && !powerArmorNormalHud;
    leases.hold = hold;
    leases.condition = durability >= 0;
    leases.objectivePopup = !objectivePopups;
    leases.enemyMeter = extrasDrawing && nameplates::Any();
    leases.experience = experienceEnabled && (drawing || extrasDrawing);
    const auto vaultBoySlot = extrasDrawing && notificationsEnabled ? overlay::VaultBoySlot() : std::nullopt;
    const auto levelUpSlot = levelUpMovie && (drawing || extrasDrawing) ? overlay::LevelUpMovieSlot() : std::nullopt;
    if (menu.uiMovie && root.IsDisplayObject()) {
        PlayLevelUpMovie(root, levelUpMovie);
        PlaceVaultBoys(static_cast<RE::HUDMenu&>(menu), *menu.uiMovie, root, vaultBoySlot, levelUpSlot);
        const ImU32 warning = fusionui::uicolors::Picked(fusionui::uicolors::Role::Warning);
        TintConditionBoy(static_cast<RE::HUDMenu&>(menu), root, !stockWidgets ? 0 : warning ? warning : overlay::StockInk());
    }
    leases.vaultBoys = vaultBoySlot && !vaultBoySlot->shown;
    leases.levelUpMovie = levelUpSlot.has_value();
    // FO4 plays its quest and perk Vault Boys in two places at once; here both move onto the one slot, so the perk
    // movie (a perk or challenge icon) stays out while the quest banner's plays there.
    leases.perkVaultBoy = vaultBoySlot && vaultBoySlot->shown && !levelUpSlot && root.IsDisplayObject() && QuestMovieAlpha(root) > 0;
    // FO4's Advance captured the render tree before this lease, so recapture or the leased clips still draw this frame.
    const bool hiding = (drawing || extrasDrawing || talking) && generation > 0 && Suppress(generation, root, leases);
    markers::ReachPastView(hiding && leases.frame && !leases.powerArmor && ClassicCompass());
    if (root.IsDisplayObject())
        HideStockBoxes(static_cast<RE::HUDMenu&>(menu), root, hiding && leases.frame && !leases.powerArmor, hiding && leases.tutorial);
    const bool arranged = root.IsDisplayObject() && hudwidgets::Arrange(root);
    if (hiding || arranged) menu.uiMovie->Capture();
    // A FusionUI modal hides this HUD (kHidesHud) but no game menu hides FO4's, which showed through (B21_Vehicles' salvage
    // menu). Another mod's screen is the same. The Console case matches kHidesHud's: FusionTools' console keeps the HUD up.
    const bool modal = loaded && !menurefs::IsOpen("Console") &&
                       (menurefs::IsOpen("FUSIONUI_CursorMenu") || menurefs::IsOpen("FUSIONUI_PauseCursorMenu") || menurefs::OtherModScreenOpen());
    if (root.IsDisplayObject() && (modal || modalHid)) {
        root.SetMember("visible", Value{!modal});
        modalHid = modal;
        menu.uiMovie->Capture();
    }
    if (static Clock::time_point due{}; root.IsDisplayObject() && Clock::now() >= due) {
        due = Clock::now() + std::chrono::seconds(1);
        static std::string last;
        if (auto line = hudwidgets::Describe(root); line != last) {
            last = std::move(line);
            spdlog::info("status HUD: HUDFramework {}", last);
        }
    }
    {
        // Logged on a change, and built only then: this runs every frame. Mode names are interned, so their pointers compare.
        std::uintptr_t modeKey = 0;
        for (const auto& mode : static_cast<RE::HUDMenu&>(menu).hudModes) modeKey = modeKey * 31 + reinterpret_cast<std::uintptr_t>(mode.modeString.c_str());
        auto key = std::tuple{shown, extrasShown, drawing, extrasDrawing, talking, hiding, leases.frame, modeKey};
        static std::optional<decltype(key)> last;
        if (last != key) {
            last = std::move(key);
            std::string modes;
            for (const auto& mode : static_cast<RE::HUDMenu&>(menu).hudModes) modes += std::format(" {}", mode.modeString.c_str());
            spdlog::info("status HUD: built frame={} extras={} drawn frame={} extras={} talking={} stock hidden={} frame lease={} modes:{}", shown,
                         extrasShown, drawing, extrasDrawing, talking, hiding, leases.frame, modes);
        }
    }
}

void HUDPreDisplay(RE::IMenu* menu)
{
    originalPreDisplay(menu);
    const auto* ui = RE::UI::GetSingleton();
    if (loaded && overlay::ExtrasDrawing() && ui && !ui->menuMode && !ui->itemMenuMode.load_unchecked()) pull::PreDisplay();
}

void StandDown(RE::IMenu& menu)
{
    mwb::Drawing(false);
    Value root, armorRoot;
    const auto armor = menurefs::Get("PowerArmorHUDMenu");
    Restore(armorLeases, Generation(armor ? armor->uiMovie.get() : nullptr, armorRoot, false));
    Restore(hudLeases, Generation(menu.uiMovie.get(), root, false));
    hudwidgets::Restore(root);
    if (root.IsDisplayObject()) {
        PlayLevelUpMovie(root, false);
        PlaceVaultBoys(static_cast<RE::HUDMenu&>(menu), *menu.uiMovie, root, std::nullopt);
        HideStockBoxes(static_cast<RE::HUDMenu&>(menu), root, false, false);
    }
    markers::ReachPastView(false);
    tutorial::SyncPromptMenu(false);
    hudReady = false;
    rewardsShown = false;
    stockQuestNotices = false;
    messagesDrawn = false;
    messagefeed::HandBack();
    rewards::Advance(std::nullopt, false);
    overlay::Publish({}, {});
    pull::Drawing(false, false);
}

void HUDAdvance(RE::IMenu* menu, float seconds, std::uint64_t time)
{
    powerarmorhud::SetHidden(!settings::Standby() && (modalHid || (powerArmorNormalHud && healthEnabled && frameDrawn)));
    static bool standingBy{};
    if (settings::Standby()) {
        // Samples stop in standby, and they are what configures these game-thread workers; one queued before this runs first.
        if (!std::exchange(standingBy, true))
            if (const auto* tasks = F4SE::GetTaskInterface())
                tasks->AddTask([] {
                    corpses::Configure(false, corpses::Filter::kKills);
                    corpses::highlight::Configure(false, corpses::highlight::Unhighlight::kInspect, corpses::Filter::kKills);
                    SyncPowerArmorCompassMarker(false);
                });
        StandDown(*menu);
        originalAdvance(menu, seconds, time);
        return;
    }
    standingBy = false;
    // The UI thread advances HUDMenu during save loads while the main thread rebuilds the player's perks: the health
    // meter's HasPerk conditions then walked a freed perk array (FindPerkInRanksVisitor crashes).
    if (menurefs::IsOpen("LoadingMenu")) return;
    // HUDComponentBase fades a widget by reading its alpha back and adding to it, so the leased
    // stock alphas go back before FO4's update; restored after it, the rads counter never faded in.
    Value root;
    Restore(hudLeases, Generation(menu->uiMovie.get(), root));
    hudwidgets::Restore(root);
    originalAdvance(menu, seconds, time);
    if (loaded) QueueSample();
    Paint(*menu, seconds);
    LeasePowerArmorCompass(IsReady());
}

// Quitting to the main menu closes HUDMenu, and no advance runs after it to drop the flags Paint keeps.
class HudCloseWatch : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
public:
    RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
    {
        if (event.opening || event.menuName != RE::HUDMenu::MENU_NAME) return RE::BSEventNotifyControl::kContinue;
        mwb::Drawing(false);
        hudReady = false;
        rewardsShown = false;
        stockQuestNotices = false;
        messagesDrawn = false;
        if (const auto* tasks = F4SE::GetTaskInterface()) tasks->AddUITask([] {
            overlay::Publish({}, {});
            pull::Drawing(false, false);
        });
        return RE::BSEventNotifyControl::kContinue;
    }
};
}

bool AdvancedCompass() { return advancedCompass && healthEnabled; }
bool CompassPowerArmor() { return advancedCompass && compassPowerArmor; }
bool CompassQuestLabels() { return AdvancedCompass() && compassQuestLabels; }
bool CompassEnemyLabels() { return AdvancedCompass() && (compassEnemyDistance || compassEnemyNames || compassEnemyLevels); }
bool CompassLocationNames() { return hudrules::ShowLocationNames(advancedCompass, compassLocationNames, healthEnabled); }

float HintBarAlpha() { return hintBarAlpha; }

float ShadowOpacity() { return shadowOpacity; }
bool RedDamageNumbers() { return redDamageNumbers; }
bool BounceDamageNumbers() { return bounceDamageNumbers; }
float DamageNumberScale() { return damageNumberScale; }
float QuestMarkerDistance() { return questMarkerDistance; }

void TeamWeaponsWanted(std::span<const std::uint32_t> actors)
{
    std::scoped_lock lock(teamWeaponMutex);
    if (!std::ranges::equal(actors, teamWeaponActors)) teamWeaponActors.assign(actors.begin(), actors.end());
}

std::vector<fusionui::screens::hud::IconRun> TeamWeapon(std::uint32_t actor)
{
    std::scoped_lock lock(teamWeaponMutex);
    const auto found = teamWeapons.find(actor);
    return found != teamWeapons.end() ? found->second : std::vector<fusionui::screens::hud::IconRun>{};
}

CompassObjective CompassObjectiveFor(std::uint32_t handle)
{
    std::scoped_lock lock(questMutex);
    const auto found = compassObjectives.find(handle);
    return found == compassObjectives.end() ? CompassObjective{} : found->second;
}

bool MainQuestTarget(std::uint32_t handle)
{
    std::scoped_lock lock(questMutex);
    return handle && std::ranges::find(mainQuestTargets, handle) != mainQuestTargets.end();
}

std::string FloatingObjectiveText(std::uint32_t handle)
{
    std::scoped_lock lock(questMutex);
    const auto found = floatingObjectiveTexts.find(handle);
    return found == floatingObjectiveTexts.end() ? std::string{} : found->second;
}

void Install()
{
    if (originalAdvance) return;
    REL::Relocation<std::uintptr_t> table{RE::VTABLE::HUDMenu[0]};
    ArmAndWrite(table, 4, originalAdvance, &HUDAdvance);
    ArmAndWrite(table, 5, originalPreDisplay, &HUDPreDisplay);
    REL::Relocation<std::uintptr_t> tutorialTable{RE::VTABLE::HUDTutorialText[0]};
    ArmAndWrite(tutorialTable, 4, tutorial::originalUpdate, &tutorial::Update);  // HUDComponentBase::UpdateDisplayObject
    static HudCloseWatch closeWatch;
    if (auto* ui = RE::UI::GetSingleton()) ui->RegisterSink<RE::MenuOpenCloseEvent>(&closeWatch);
    overlay::Register();
    messagefeed::Install();
    mwb::Install();
    if (auto* settings = RE::GameSettingCollection::GetSingleton()) {
        const auto text = [&](const char* name) {
            const auto* setting = settings->GetSetting(name);
            return setting && setting->GetType() == RE::Setting::SETTING_TYPE::kString ? std::string(setting->GetString()) : std::string{};
        };
        noticePrefixes = {text("sHUDStarted"), text("sHUDCompleted"), text("sHUDFailed"), text("sDiscoveredText")};
    }
    for (auto& row : iconKeywords) row.keyword = fusionframework::forms::LookupForm<RE::BGSKeyword>(row.id, "Fallout4.esm");
    damage::Install();
    hits::Install();
    InstallCrosshairPresentation();
    spdlog::info("status HUD: HUDMenu capture and native HUD installed");
}

void BeforeLoad()
{
    mwb::Drawing(false);
    nameplates::Clear();
    messagefeed::Clear();
    loaded = false;
    damage::SetEnabled(false);
    damage::Clear();
    ++epoch;
    {
        std::scoped_lock lock(weaponIconMutex);
        durability = leftDurability = -1;
        conditionThreshold = leftConditionThreshold = 0;
        weaponRuns.clear();
        explosiveRuns.clear();
        conditionArt.clear();
        equippedArt.clear();
        leftConditionArt.clear();
        leftGun.reset();
        ammoName.clear();
        explosiveName.clear();
    }
    ammoDrawn = false;
    explosiveCount = -1;
    { std::scoped_lock lock(effectMutex); effectIcons.clear(); effectStacks.clear(); replacedEffectCategories.clear(); }
    feral = -1;
    glow = 0;
    hunger = thirst = hygiene = scriptHygiene = -1;
    bodyTemperature = ambientTemperature = windSpeed = scriptBodyTemperature = scriptAmbientTemperature = scriptWindSpeed = NAN;
    hpPercent = radsPercent = apPercent = coreCharge = -1;
    fatiguePercent = 0;
    healingPercent = 0;
    magicka::Clear();
    insideArea = false;
    {
        std::scoped_lock lock(questMutex);
        questRows.clear();
        floatingObjectiveTexts.clear();
        compassObjectives.clear();
        mainQuestTargets.clear();
        questTracker.Clear();
    }
    { std::scoped_lock lock(combatMutex); combatMeters = {}; }
    experienceTimer.Clear();
    gameExperience.Clear();
    gameExperienceTimer.Clear();
    {
        std::scoped_lock lock(experienceMutex);
        playerExperience = {};
    }
    crippledLimbs = 0;
    playerLevel = 1;
    {
        std::scoped_lock lock(placeMutex);
        currentPlace = {};
    }
    {
        std::scoped_lock lock(trackMutex);
        activateTarget = {};
        compassDial.reset();
        compassNorth = 0.0F;
    }
    // Load messages arrive on the main thread while the UI job may be advancing HUDMenu; painting
    // here raced Scaleform's AS3 collector (crash in RefCountCollector::Collect).
    if (const auto* tasks = F4SE::GetTaskInterface()) tasks->AddUITask([] {
        if (const auto menu = menurefs::Get<RE::HUDMenu>()) Paint(*menu);
    });
}

void AfterLoad()
{
    ++epoch;
    loaded = true;
}

void RegisterScript()
{
    if (const auto* papyrus = F4SE::GetPapyrusInterface(); !papyrus || !papyrus->Register(BindNeedsScript))
        spdlog::error("status HUD: could not register the FusionHUD:Needs script functions");
}
void PreviewEquipment(fusionui::screens::hud::Right& right)
{
    right.weaponLabel = mwb::SampleLabel();
    std::scoped_lock lock(weaponIconMutex);
    right.weaponIcon = "hud.condition";
    right.weaponRuns = weaponRuns;
    right.weaponRunsGrid = weaponRunsGrid;
    right.equippedArt = !equippedArt.empty() ? equippedArt : !conditionArt.empty() ? conditionArt : weaponRuns;
    if (right.equippedArt.empty()) {
        right.equippedArt = {{1, 0, 13}, {0, 1, 15}, {0, 2, 12}, {1, 3, 4}, {7, 3, 1},
                             {1, 4, 3}, {4, 4, 4}, {0, 5, 4}, {0, 6, 3}};
    }
    // The names are part of the counters' pieces, so the pieces are measured with them only while they are on.
    if (showAmmoName) right.ammoName = ammoName.empty() ? "10mm Round" : ammoName;
    if (showGrenadeName) right.explosiveName = explosiveName.empty() ? "Frag Grenade" : explosiveName;
}

bool IsReady() { return loaded && hudReady; }
bool RewardsShown() { return loaded && rewardsShown; }
bool StockQuestNotices() { return loaded && stockQuestNotices; }
bool DrawsMessages() { return loaded && messagesDrawn; }
bool DrawsAp() { return IsReady() && apDrawn; }

bool NoticesOverMenu()
{
    if (menurefs::IsOpen("PipboyMenu")) return true;
    // FO4 keeps its messages up over a workbench (scrap, craft and pickup notices).
    if (menurefs::IsOpen("ExamineMenu")) return !menurefs::IsOpen("PauseMenu");
    // And over workshop mode: building's XP meter and the help lines.
    if (menurefs::IsOpen("WorkshopMenu")) return !menurefs::IsOpen("PauseMenu");
    // And over lockpicking: FO4's messages and prompt panel ("Hold [V] to open Workshop menu." after workshop mode) stay up.
    if (menurefs::IsOpen("LockpickingMenu")) return !menurefs::IsOpen("PauseMenu");
    // And over favorites, which can stay open while people talk.
    if (menurefs::IsOpen("FavoritesMenu")) return !menurefs::IsOpen("PauseMenu");
    // And over a terminal, where a page often starts or completes a quest.
    if (menurefs::IsOpen("TerminalMenu")) return !menurefs::IsOpen("PauseMenu");
    // FO4 keeps a conversation's HUD mode on after DialogueMenu closes (up to about a second with the dialogue camera), and
    // sets it for lines spoken without the menu; going by the menu alone showed FO4's subtitles then.
    if (!conversationMode && !menurefs::IsOpen("DialogueMenu")) return false;
    // Menus a conversation can open over itself (trade, the barber, the pause menu...) hide the notification group.
    constexpr const char* kOverDialogue[] = {"ContainerMenu", "BarterMenu", "ExamineMenu", "WorkshopMenu", "LooksMenu", "BookMenu",
                                             "TerminalMenu", "CookingMenu", "LevelUpMenu", "PauseMenu", "SPECIALMenu", "VATSMenu"};
    return std::none_of(std::begin(kOverDialogue), std::end(kOverDialogue), [](const char* name) { return menurefs::IsOpen(name); });
}
}
