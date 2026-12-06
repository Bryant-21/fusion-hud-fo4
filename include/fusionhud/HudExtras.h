#pragma once
#include "fusionhud/Hud.h"
#include "fusionui/modern/Theme.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace fusionui::screens::hud {
    // ---- World-anchored ----

    struct DamageNumber {
        ImVec2 at;          // stage point of the hit
        int value = 0;
        bool crit = false;      // bonus damage: larger, brighter
        bool resisted = false;  // the target resisted it: smaller, dimmer
        float age = 0.0F;
        ImU32 base = 0;         // [DamageNumbers] sColor "red": the game's warning colour; 0 takes the HUD colour
    };
    // Expired when age > core::hud::DamageNumberLife(crit).
    void DamageNumbers(std::span<const DamageNumber> numbers, float alpha);

    // FO76's EnemyHealthMeter frames: hostile (red bar), friendly (gold) or neutral (HUD colour).
    enum class Disposition { Hostile, Neutral, Friendly };
    // EncounterHolder: the icon after the name. Skull for a tougher-than-you enemy, Target for a hunted
    // one; the level (1 easy, 2 medium, 3 difficult) picks the art.
    enum class EncounterType { None, Skull, Target };
    struct Nameplate {
        ImVec2 at;          // stage point above the actor's head
        float scale = 1.0F; // distance scale, about `at`
        std::string name;
        int level = -1;
        int stars = 0;
        bool legendary = false;  // boss crown over the level box
        EncounterType encounter = EncounterType::None;
        int encounterLevel = 0;  // 1..3; 0 hides the encounter icon
        Disposition disposition = Disposition::Hostile;
        ImU32 color = 0;    // team colour; 0 = the disposition's palette colour
        float health = 1.0F;
        float trail = -1.0F;  // health before the last hit, drawn dim behind the fill (< health hides)
        bool expanded = false;           // health numbers + resistances under the bar
        std::string healthText;          // "325/500"
        std::vector<Resistance> resistances;
        std::vector<std::string> dots;   // damage-over-time running on the target: damage.* keys, right of the bar
    };
    // EncounterHolder art for a type and level ("" when hidden).
    inline std::string_view EncounterIcon(EncounterType type, int level) {
        constexpr std::string_view kSkull[] = {"hud.enemy.skull", "hud.enemy.skull.elite", "hud.bounty"};
        constexpr std::string_view kTarget[] = {"hud.enemy.target", "hud.enemy.target.elite", "hud.enemy.target.boss"};
        if (type == EncounterType::None || level < 1) return {};
        const int i = (level > 3 ? 3 : level) - 1;
        return type == EncounterType::Skull ? kSkull[i] : kTarget[i];
    }
    void Nameplates(std::span<const Nameplate> plates, const Palette& palette, float alpha);

    // SharedQuest, Briefcase, Terminal and Alert are FO76's other floating markers (icon art).
    // QuestDistance / QuestNPC: FloatingTarget's mid-distance and actor-target quest frames (mapmarkerlibrary.swf).
    enum class MarkerKind { QuestMain, Quest, Target, Recon, Icon, SharedQuest, Briefcase, Terminal, Alert, QuestDistance, QuestNPC };
    // FO4's floating marker type (HUDMarkerData's MarkerIconTypes); the FO4, Skyrim, Starfield and Fallout 3 / New Vegas
    // styles draw their own game's art by it, FO76 by `kind`.
    enum class MarkerType { Quest, QuestDoor, PlayerSet, Location, Companion, PowerArmor, Enemy, EnemyTargeted, Recon };
    struct WorldMarker {
        ImVec2 at;  // icon base
        MarkerKind kind = MarkerKind::Quest;
        std::string icon;   // MarkerKind::Icon only
        std::string label;  // objective text beside quest markers, wraps at 364, up to seven lines
        float alpha = 1.0F;
        float pulseAge = -1.0F;  // active quest: seconds into the looping 2 s pulse round the icon (< 0 hides)
        MarkerType type = MarkerType::Quest;
        std::string distance;  // "120m": Starfield prints it under the marker
        bool hostile = false;  // FO4 tints a hostile target's marker (SetToHUDColor)
    };
    void WorldMarkers(std::span<const WorldMarker> markers, const Palette& palette, float alpha);

    enum class Reticle { None, Dot, Standard, Activate, Command };
    struct Crosshair {
        Reticle state = Reticle::Standard;
        float spread = 19.0F;    // Standard tick radius (FO76 default 19)
        bool hostile = false;    // aiming at a hostile: red
        // [Crosshair] sHitMarker in core::hud::HitMarkerStyle's order (0 = the HUD style's game): whose hit, critical and kill
        // markers draw from the player's last hit, kill and critical (seconds; < 0 none).
        int hitStyle = 0;
        // [Crosshair] sStyle in core::hud::CrosshairSet's order (0 = the HUD style's game): whose crosshairs draw.
        int set = 0;
        float strikeAge = -1.0F, killAge = -1.0F, critAge = -1.0F;
        bool heavy = false, critical = false;  // the last hit struck a weak spot / was a critical
        // A fusionui::crosshairs key per Reticle state; empty draws the style's own.
        std::array<std::string, 5> overrides{};
        // [Crosshair] bWeaponReticles: the equipped weapon's kind (hudrules::WeaponReticle), which the drawing style turns
        // into its own crosshair for Standard unless `overrides` names one. Empty: off or no kind.
        std::string weapon;
    };
    void CrosshairGroup(const Crosshair& crosshair, const Palette& palette, float alpha);

    enum class Explosive { Grenade, Mine, Car };
    struct ExplosiveWarning {
        float bearing = 0.0F;  // radians from straight ahead, clockwise
        Explosive kind = Explosive::Grenade;
        float alpha = 1.0F;
        float age = 0.0F;  // seconds shown; drives the 28-frame warning pulse
    };
    void ExplosiveWarnings(std::span<const ExplosiveWarning> warnings, const Palette& palette, float alpha);
    // FO76's DpadMap_mc ([Heal] bPopup): the quick key just pressed lit on a D-pad cross, beside what it used and how many
    // are left ("STIMPAK x 11"). `alpha` carries its fade.
    enum class Dpad : std::uint8_t { Up, Right, Down, Left };
    struct DpadPopup {
        Dpad pressed = Dpad::Right;
        std::string label;
        float alpha = 1.0F;
    };
    void DpadPopupGroup(const DpadPopup& popup, const Palette& palette, float alpha);
    // FO76's ScreenEdgeHitIndicator ([Status] bEdgeHitFlash): red bands on the screen edges a hit on the player came from,
    // each edge's strength 0..1 (top, right, bottom, left; edgeflash::Flash). One look in every style.
    void EdgeHitFlash(const std::array<float, 4>& strength, const Palette& palette, float alpha);

    // ---- Panels and toasts ----

    // Item is a provider's fact (one received item); the HUD turns it into Legendary or a plain pickup message.
    enum class RewardKind { Legendary, Rewards, QuestStarted, EventCompleted, QuestCompleted, Discovered, Item };
    struct Reward {
        RewardKind kind = RewardKind::Legendary;
        std::string header;              // "EVENT COMPLETED", "NEW!" (Legendary shows it when set)
        std::string title;
        std::vector<std::string> lines;  // Legendary: effect lines; Rewards: one item per line
        int stars = 0;                   // Legendary reveal stars
        std::string description;         // QuestStarted / QuestCompleted: the description phase after the name
        std::string prompt;              // QuestStarted: "HOLD [Y] TO TRACK" under the Vault Boy (reward.vaultboy art)
        float age = 0.0F;
        float movieAlpha = -1.0F;        // >= 0: a quest title paired with FO4's quest Vault Boy fades with it
        // Item facts: a new id per reward; the game's TESBoundObject* and its instance's ExtraDataList* (may be null).
        std::uint32_t id = 0;
        const void* form = nullptr;
        const void* extra = nullptr;
        int count = 1;
    };
    float RewardLife(const Reward& reward);
    // Producers run outside the render context and must supply their cached family.
    float RewardLife(const Reward& reward, modern::theme::Family family);
    void RewardBanner(const Reward& reward, const Palette& palette, float alpha);

    // HUDCurrencyUpdatesWidget: one transaction at a time (queue them; the next starts when
    // age > CurrencyLife()). The total slides in beside the icon, "+N" drops in, then the total rolls.
    struct CurrencyUpdate {
        std::string icon = "currency.caps.hud";  // currency.* key (caps: the HUD cap, not the menu one)
        int before = 0, change = 0;
        float age = 0.0F;
    };
    void CurrencyFlyout(const CurrencyUpdate& update, float alpha);

    // challengeupdateflyout: progress on one challenge ("Kill a Mutant Hound  2/3").
    struct ChallengeProgress {
        std::string text;
        int current = 0, total = 1;
        float age = 0.0F;
    };
    float ChallengeFlyoutLife();
    void ChallengeUpdate(const ChallengeProgress& progress, float alpha);
    // challengeflyout: "CHALLENGE COMPLETE!" with the reward: a picture (perk pack, atoms...) when the
    // caller has one, else big label + value ("XP" "+50").
    struct ChallengeDone {
        std::string header = "CHALLENGE COMPLETE!";
        std::string text;               // "Kill a Mutant Hound (3/3)"
        std::string rewardLabel, rewardValue;
        ImTextureID rewardImage{};
        float age = 0.0F;
    };
    void ChallengeComplete(const ChallengeDone& done, float alpha);

    struct TeamMember {
        std::string name, subtitle;  // subtitle: shared perk / status
        float health = 1.0F;
        ImTextureID portrait{};      // 0: no picture
        bool downed = false, leader = false;
        float rads = 0.0F;           // 0..1 of max, eats the meter from the right
        int level = -1;              // "[99]" after the name; < 0 hides it
        bool levelUp = false;        // level-up badge beside the level
        enum class Voice { None, HasMic, Speaking, Muted, Channel } voice = Voice::None;
    };
    // Portrait presentation (Tales' companion options): side in stage units, shape, a tile behind the picture
    // (0: none), a border in the row colour, a drop shadow, and compact rows: the portrait alone with health
    // and radiation as a bar beside a square tile or a ring round a circle.
    struct TeamLook {
        float portrait = 56.0F;
        enum class Shape { Square, Rounded, Circle } shape = Shape::Square;
        ImU32 background = 0;
        bool border = false, shadow = false, compact = false;
    };
    // Rows stacked upward from the HP bar, left edge.
    void TeamRows(std::span<const TeamMember> team, const Palette& palette, float alpha, const TeamLook& look = {});

    // RevivePrompt_334: what a downed player sees.
    struct Revive {
        std::string title = "CRITICALLY INJURED";
        int seconds = 30;                    // bleed-out timer
        std::string hint = "[TAB] GIVE UP";
        float hold = 0.0F;  // 0..1 of the give-up hold; a bar under the hint while > 0
    };
    void RevivePrompt(const Revive& revive, float alpha);

    // A provider's mode prompts (FUSIONHUD_PromptPanel): C.A.M.P., tent and power armor placement.
    struct PromptPanel {
        std::string title, subtitle;
        std::string status;  // a refusal in the hostile colour; empty none
        struct Prompt {
            std::string key, label;
            bool operator==(const Prompt&) const = default;
        };
        std::vector<Prompt> prompts;
        bool operator==(const PromptPanel&) const = default;
    };
    void PromptPanelOverlay(const PromptPanel& panel, const Palette& palette, float alpha);

    struct LootRow {
        std::string text;
        int count = 1;
        std::string components;  // junk "Gear (2), Screw" shown under the panel for the selected row
        // Inline flags after the name, as FO76's ItemText rows: favourite heart, legendary stars, set bonus,
        // "+" better than equipped, quest item, tagged-for-search magnifier.
        bool favorite = false, setBonus = false, better = false, quest = false, tagged = false;
        int stars = 0;
        float condition = -1.0F;  // 0..1 condition bar: the CND column when columns show, else at the right (< 0 hides)
        ImU32 rarity = 0;         // rarity pip colour at the row's right edge (0 hides)
        std::vector<IconRun> runs;  // the item's rendered icon before the name
        std::string icon;           // its category glyph (item.* key), drawn while `runs` is empty; both empty hides
        // WT, VAL and V/W (value per unit weight) columns, as Tales' Flash quick loot showed them; < 0 is "--".
        float weight = -1.0F;
        int value = -1;
        ImU32 tint = 0;  // the icon's colour ([General] sIconColors); 0 = the row's ink
        bool locked = false;  // the padlock after the name (item locks)
        bool unique = false;  // FO76's unique gem after the name and stars
    };
    struct QuickLoot {
        std::string title;
        std::string search;  // the list's search query; shown while non-empty or `searching`
        bool searching = false;
        std::vector<LootRow> rows;
        int selected = 0;
        std::string weight;  // "183/250"
        struct Hint {
            std::string key, label;
            std::uint32_t pad = kNoPad;
        };
        std::vector<Hint> hints;
        bool statsCard = false;  // the selected row's WEIGHT / VALUE / CONDITION card under the hints
        bool crime = false;      // taking is stealing: the hints draw in the hostile colour
        bool framed = true;      // false: the title and hints alone, no list frame or carry weight (workbenches, stations)
    };
    void QuickLootPanel(const QuickLoot& loot, const Palette& palette, float alpha);

    // A junk item's component; `tagged` = tagged for search (the magnifier after it).
    struct HoverComponent {
        std::string name;
        int count = 1;
        bool tagged = false;
    };
    struct ItemHover {
        std::string icon;        // item.* key: the category glyph, drawn when `runs` is empty
        std::vector<IconRun> runs;  // the item's catalog or rendered icon
        std::string name;
        std::vector<HoverComponent> components;
        std::string key = "E", action = "TAKE";
        int stars = 0;
        bool crime = false;      // activating is a crime (STEAL): the prompt draws in the hostile colour
        // statsCard: DAMAGE / ARMOR / WEIGHT / VALUE / CONDITION under the name, the key below it (< 0 hides a line)
        bool statsCard = false;
        float weight = -1, condition = -1, damage = -1, armor = -1;
        int value = -1;
        ImU32 tint = 0;  // the icon's colour ([General] sIconColors); 0 = the ink
        bool unique = false;  // FO76's unique gem after the name and stars
        bool tagged = false;  // FO4's tagged-for-search magnifier after the name (a component is tagged)
        std::uint32_t pad = kNoPad;  // `key`'s pad button
        // FO4's second rollover hint ("R) PLAY" on a holotape); empty when the stock bar shows one hint
        std::string secondKey, secondAction;
        std::uint32_t secondPad = kNoPad;
        std::vector<RolloverHint> extra;  // a provider's hints after FO4's (the FO76 style draws them)
    };
    void ItemHoverDetails(const ItemHover& item, const Palette& palette, float alpha);

    // FO4's own HUD messages ("Radio signal lost.", "... Installed") and objective popup rows, as HUDMenu shows
    // them: `alpha` is the stock row's fade, so the native rows keep FO4's queue and timing.
    struct HudMessage {
        std::string text;
        bool radio = false;
        float alpha = 1.0F;
    };
    struct ObjectiveUpdate {
        std::string text;
        bool completed = false;
        float alpha = 1.0F;
    };
    struct Messages {
        std::vector<HudMessage> messages;      // top to bottom, as FO4 stacks them
        std::vector<ObjectiveUpdate> objectives;
    };
    void MessageList(const Messages& messages, const Palette& palette, float alpha);

    // The location name FO4 shows on entering a place ("Sanctuary"), at the stock fade.
    struct LocationName {
        std::string text;
        float alpha = 1.0F;
    };
    void LocationText(const LocationName& location, const Palette& palette, float alpha);

    // The dialogue or general subtitle FO4 shows bottom centre (speaker empty when the game hides it), at the stock fade.
    struct Subtitle {
        std::string speaker, text;
        float alpha = 1.0F;
    };
    void SubtitleText(const Subtitle& subtitle, const Palette& palette, float alpha);

    // The box a playing Vault Boy movie (FO4's quest and perk SWFs) fills. The game plays the movie in its own clip,
    // which the HUD moves onto this box; the style draws only the slot (an outline in the layout editor).
    struct VaultBoySlot {
        bool preview{};       // layout editor: outline the slot
        bool playing = true;  // a movie is up: notices stack clear of it (the slot is laid out either way)
    };
    void VaultBoyFrame(const VaultBoySlot& slot, const Palette& palette, float alpha);

    // HUDMenu's smaller widgets, each at its stock fade (`alpha`): RightMeters_mc's survival fatigue gain
    // (FatigueWarning_mc), Pip-Boy light (FlashLightWidget_mc) and power armor no-power prompt
    // (PowerArmorLowBatteryWarning_mc.WarningTextHolder_mc) and the tutorial popup (TutorialText_mc with its
    // TutorialHeads_mc). The crippled-limb Vault Boy (TopRightGroup_mc.VaultBoyCondition_mc) is never redrawn: FO4's shows,
    // tinted in the style's ink ([Status] bStockWidgets).
    struct FatigueWarning {
        float alpha = 1.0F;
    };
    void FatigueGain(const FatigueWarning& fatigue, const Palette& palette, float alpha);
    struct Flashlight {
        float alpha = 1.0F;
    };
    void FlashlightIndicator(const Flashlight& light, const Palette& palette, float alpha);
    // sPANoPowerExitPrompt as the stock field shows it ("No Power. Hold E to Exit."), as a plate in the style's look.
    struct PowerArmorWarning {
        std::string text;
        float alpha = 1.0F;
    };
    void PowerArmorWarningPlate(const PowerArmorWarning& warning, const Palette& palette, float alpha);
    struct Tutorial {
        std::string text;
        int head = 0;  // TutorialHeads_mc's Head_00..02, picked at random by the movie
        float alpha = 1.0F;
    };
    void TutorialPopup(const Tutorial& tutorial, const Palette& palette, float alpha);

    struct CampHint {
        std::string text;        // "C.A.M.P. UNAVAILABLE HERE"
        std::string key, action; // optional prompt
    };
    void CampHintBanner(const CampHint& hint, const Palette& palette, float alpha);
}
