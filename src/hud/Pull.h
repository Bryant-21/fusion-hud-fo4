#pragma once
// Engine objects cross as opaque pointers.
#include "death/core/DeathRules.h"
#include "fusionhud/Abi.h"
#include "hud/RequirementRows.h"
#include "fusionhud/Codec.h"
#include "fusionhud/HudExtras.h"
#include "fusionhud/HudOverlays.h"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace fusionhud::pull {
    namespace hud = fusionui::screens::hud;

    std::string Style();
    FUSIONHUD_Actor Actor(const void* actor);
    FUSIONHUD_Status Status();

    struct Encounter {
        std::uint32_t id{};
        std::string name;
        float health{};
        bool hostileTarget{};
    };
    std::vector<Encounter> Encounters();

    FUSIONHUD_Quest Quest(const void* quest);
    FUSIONHUD_Objective Objective(const void* quest, std::uint32_t index);

    struct Effect {
        std::uint32_t set{};
        std::string icon, replaces;
        bool negative{}, hide{};
    };
    Effect EffectOf(const void* effect);
    struct EffectCard {
        std::string icon;
        bool negative{};
        float remaining{-1};
        int stacks{};
    };
    std::vector<EffectCard> EffectCards();

    struct Weapon {
        std::uint32_t set{};
        float condition{-1}, leftCondition{-1};
        float conditionThreshold{}, leftConditionThreshold{};
        std::string iconKey;
    };
    Weapon EquippedWeapon();

    struct Icon {
        int grid{};
        std::vector<hud::IconRun> runs;
        bool pending{};
    };
    std::optional<Icon> IconFor(const std::string& key);

    struct ItemLabel {
        int stars{};
        std::string text;
        bool unique{};
    };
    ItemLabel LabelOf(const std::string& text);

    FUSIONHUD_MarkerArea MarkerArea(std::uint32_t handle, std::int32_t iconType);

    struct Overlays {
        std::optional<hud::Reward> reward;
        bool rewardNotice{};
        std::optional<hud::CurrencyUpdate> currency;
        std::optional<hud::ChallengeProgress> challenge;
        std::optional<hud::ChallengeDone> challengeDone;
        std::optional<hud::Revive> revive;
        std::optional<hud::ReputationUpdate> reputation;
        std::optional<hud::RadioFlyout> radio;
        std::optional<hud::CasinoResult> casino;
        std::optional<hud::CasinoFanfare> fanfare;
        std::optional<std::pair<hud::VatsOverlay, std::vector<codec::WorldPoint>>> vats;
        std::optional<FUSIONHUD_Experience> xp;
        float holdProgress{-1};
        std::optional<hud::PromptPanel> prompts;
    };
    Overlays Advance(const FUSIONHUD_Tick& tick);
    // Extra quest tracker rows: (row, leads the tracked quests).
    std::vector<std::pair<hud::Quest, bool>> TrackerRows();
    void Drawing(bool frame, bool extras);
    void PreDisplay();

    struct TeamRow {
        std::uint32_t id{};
        hud::TeamMember member;
        const std::uint8_t* rgba{};  // valid only inside the Team() callback
        std::uint32_t side{};
        std::uint64_t revision{};
    };
    struct TeamLook {
        float portrait{56};
        int shape{}, background{};
        bool border{}, shadow{}, compact{}, weapon{};
        float backgroundOpacity{1};
        bool softBorder{}, tint{};
    };
    std::optional<TeamLook> TeamRows(void (*row)(void* context, const TeamRow& row), void* context);
    template <class Row>
    std::optional<TeamLook> Team(Row& row) {
        return TeamRows([](void* context, const TeamRow& value) { (*static_cast<Row*>(context))(value); }, &row);
    }

    std::optional<int> PipboyQuestCategory(const void* quest);
    std::optional<std::uint32_t> SpellIcon(const void* spell);
    bool PipboyItemPowerArmor(const void* object);
    void PipboyRow(const FUSIONHUD_PipboyRow& row);
    struct EffectTimer {
        std::string name, remaining;
    };
    std::vector<EffectTimer> EffectTimers();
    struct Hotkey {
        std::string provider, id, key, label;
        bool enabled{};
        std::uint32_t flags{}, keyboard{}, gamepad{};
        float gamepadHold{};
        std::uint32_t gamepadChord{};  // the Pip-Boy's chord modifier held before `gamepad` (hotkeypads::Assign); 0: none
    };
    std::vector<Hotkey> PipboyHotkeys();
    void PressHotkey(const std::string& provider, const std::string& id);
    std::string QuickBoyScreen();
    struct MapArea {
        std::uint32_t world{}, cell{};
        double x{}, y{}, radius{};
        bool hostile{};
    };
    std::vector<MapArea> MapAreas();
    struct CompassPoint {
        double x{}, y{}, z{};
        std::string icon, label;
    };
    std::vector<CompassPoint> CompassPoints();

    struct InspectEffect {
        std::string name, text;
        int stars{};
    };
    struct InspectItem {
        int stars{};
        std::optional<float> condition;
        bool setItem{}, setActive{};
        float chargeScale{1};
        float conditionThreshold{};
        bool unique{};
        std::vector<InspectEffect> effects;
        std::vector<RequirementRow> requirements;
    };
    InspectItem InspectItemOf(const FUSIONHUD_InspectSubject& subject);
    struct InspectHint {
        std::string provider, id, key, gamepad, label;
        bool enabled{}, workbench{};
        std::uint32_t keyboard{};  // 0: the provider reads its own key and pad button
        bool operator==(const InspectHint&) const = default;
    };
    struct BenchMode {
        struct Row { std::string name; bool missing, tagged; };
        std::string provider, corner, header, primary, secondary;
        bool primaryEnabled{}, secondaryEnabled{};
        std::vector<Row> rows;
    };
    struct InspectFrame {
        bool hide{};
        std::vector<InspectHint> hints;
        BenchMode bench;
    };
    InspectFrame InspectFrameOf(const FUSIONHUD_InspectSubject& subject);
    std::vector<InspectHint> BenchHintsOf(const RE::ExamineMenu& menu);
    void PressInspectHint(const std::string& provider, const std::string& id);

    struct FavoritesSlot {
        float conditionThreshold{};
        std::optional<float> condition;
        std::string art;
        bool toLeftHand{};
    };
    FavoritesSlot FavoritesSlotOf(const FUSIONHUD_FavoritesSubject& subject);
    void FavoritesAction(const FUSIONHUD_FavoritesSubject& subject, const char* action);
    bool FavoritesTent();
    void PlaceFavoritesTent();

    struct ItemRow {
        bool levelLocked{};
        std::optional<float> freshness;
        std::string icon, art;
        std::optional<float> weight;
        std::optional<float> previewSize;
        std::optional<float> condition;
        float conditionThreshold{};
        float conditionBarWidth{}, conditionBarHeight{};  // 0: the card's own size
        int stars{};
        bool unique{};
    };
    ItemRow ItemRowOf(const FUSIONHUD_ItemSubject& subject);
    void QuickLootUpdate(void* model, const void* target, int phase);
    bool QuickLootTake(void* model, bool activate);
    // FUSIONHUD_Provider's lootContainer: `container` (RE::TESObjectREFR*) is about to be listed.
    void LootContainer(const void* container, const void* corpse, bool opened);
    bool HealBlocked(int key);
    // FUSIONHUD_Provider's rolloverHints: every provider's hints for the rollover over `reference` (NULL: none).
    std::vector<fusionui::screens::hud::RolloverHint> RolloverHints(const void* reference);

    std::optional<death::ProviderFrame> DeathFrame();
    void DeathAction(const std::string& provider, std::uint32_t sequence);

    bool AnyProvider();
    // Paths are checked here: relative under Data, of the right kind.
    struct MenuArt {
        std::string label, path;
        float x{}, y{}, width{}, height{};
        int frames{1}, columns{1};
        float fps{30};
        bool loop{true};
        bool operator==(const MenuArt&) const = default;
    };
    struct MenuMedia {
        std::string music, video;
        float musicVolume{1};
        int musicFadeMs{-1};
        std::vector<MenuArt> art;
        std::string background, logo;  // a conversion's title images (.dds under Data), drawn over the stock video
        bool shadeRows{};  // a dark side behind the rows, for a background too bright to read them on
    };
    MenuMedia MainMenuMedia();

    struct LoadBackdrop {
        std::uint32_t width{}, height{};
        std::vector<std::uint8_t> rgba;
        bool hideModel{};
        std::string path;  // instead of rgba: a .dds under Data, a converted game's loading art
        std::string text;  // the provider's tip in place of the game's; empty keeps it
    };
    // `location`: the RE::BGSLocation* the load goes into (LoadingMenu::loadLocation), may be null.
    LoadBackdrop LoadScreenBackdrop(const void* location);
}
