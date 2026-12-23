#pragma once
#include "core/WeaponDps.h"
#include "fusionui/Abi.h"
#include "fusionui/screens/Inventory.h"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fusionhud::inspect {
    enum class ItemKind { kWeapon, kArmor, kPowerArmor, kOther };

    enum class RowKind { kLegendary, kCondition, kMulti, kAmmo, kStandard, kFireMode, kValue };

    struct Component {
        std::string text;
        int count{1};
        int favorite{};
        bool taggedForSearch{};
    };

    // One entry of ExamineMenu's final ItemCardInfoList (engine, IIF, CSF or any plugin), flattened by the host.
    // `displayType` is -1 for engine rows.
    struct SourceRow {
        std::string text;
        std::string id;
        std::string value;
        double difference{};
        int diffRating{};
        int precision{};
        std::optional<double> originalValue;
        int damageType{-1};
        int displayType{-1};
        double fillPct{-1.0};
        bool showValue{true};
        std::string valueText;
        // Engine `showAsDescription` rows repeat the legendary text the header already shows.
        bool description{};
        // IIF two-box rows (displayType 2): the title stays in `text`; rightBox is the main box.
        std::string leftTag;
        std::string leftValue;
        std::string rightTag;
        std::string rightValue;
        // Timed consumable effects; these rows get the timer icon.
        double duration{};
        // The engine's own number, before stock formatting; absent when the row sent text.
        std::optional<double> number;
        std::vector<Component> components;
        std::string icon;  // before the value
    };

    // DamageIcon's type for damage over time that no resistance covers.
    inline constexpr int kBleedDamageType = 100;

    struct DamageOverTime {
        int damageType{};
        double perSecond{};
        int seconds{};
    };

    struct WeaponStats {
        double apCost{};
        int capacity{};
        bool automatic{};
        bool usesAmmo{};
        bool holdToCharge{};
        double fullPowerSeconds{};
        // minPowerPerShot times the providers' charge scale: 0.5 shows as a Charge Bonus of 50.
        double chargeBonus{};
        int projectiles{1};
        std::vector<DamageOverTime> overTime;
    };

    // Charge Time and Charge Bonus show only for weapons that charge while held.
    [[nodiscard]] std::string FireModeKey(const WeaponStats& weapon);
    [[nodiscard]] bool ShowsCharge(const WeaponStats& weapon);

    struct Effect {
        std::string name;
        std::string text;
        int stars{};
    };

    struct CardInput {
        ItemKind kind{ItemKind::kWeapon};
        std::string title;
        int stars{};
        std::vector<Effect> effects;
        std::vector<SourceRow> rows;
        std::optional<WeaponStats> weapon;
        std::optional<WeaponStats> compareWeapon;
        // 0..2 CND meter from a provider; it replaces any engine CND row.
        std::optional<double> condition;
        std::vector<std::string> modNames;
        std::vector<std::string> keywords;
        // Items in the selected stack; above one the card adds a stack weight row.
        int count{1};
        bool setItem{}, setActive{};
        double fireRateMult{kFireRateMult};
    };

    struct RowPart {
        std::string value;
        int damageType{-1};
        double difference{};
        int diffRating{};
        int precision{};
        std::optional<double> originalValue;
        std::optional<double> number;
        bool overTime{};
    };

    struct CardRow {
        RowKind kind{RowKind::kStandard};
        std::string label;
        std::string value;
        double difference{};
        int diffRating{};
        int precision{};
        std::optional<double> originalValue;
        double fillPct{-1.0};
        bool showValue{true};
        std::string valueText;
        int stars{};
        std::vector<RowPart> parts;
        double duration{};
        std::vector<Component> components;
        std::optional<double> number;  // the engine's own value, before formatting
        std::string icon;
    };

    struct StarredLine {
        std::string text;
        int stars{};
        bool description{};  // an engine showAsDescription row of a non-equipment item
    };

    struct Card {
        std::string title;
        int stars{};
        std::vector<StarredLine> effects;
        std::vector<CardRow> rows;
        std::vector<StarredLine> mods;
        std::vector<std::string> typeLine;
        int projectiles{1};
        int count{1};
        bool setItem{}, setActive{};
    };

    // Labels of the rows the card derives itself; the engine compares them (RateDerivedRows).
    inline constexpr std::string_view kApCost = "$APCost";
    inline constexpr std::string_view kFood = "$CardFood", kWater = "$CardWater";
    inline constexpr std::string_view kChargeTime = "Charge Time";
    inline constexpr std::string_view kChargeBonus = "Charge Bonus";

    // FO4 gives every damage row the change of the total; `original` (damage type, value) makes each row's its own.
    void CompareDamage(std::vector<SourceRow>& rows, std::span<const std::pair<int, double>> original);
    // A recipe has no item to compare with, yet FO4 rates its rows against the equipped weapon or nothing.
    void ClearComparison(std::vector<SourceRow>& rows);
    // FO4 gives a description row per effect and its ItemCard shows only the last: Addictol's cures all read "HP".
    void KeepLastDescription(std::vector<SourceRow>& rows);

    // What Survival reads off an aid item (HC_ManagerScript); the stages run 0 (fed, hydrated) to 5.
    struct Sustenance {
        int price{};
        bool food{}, hungers{}, quenches{}, parches{}, cola{};
        int hungerStage{}, thirstStage{};
    };
    struct SustenanceChange {
        int food{}, water{};
        bool operator==(const SustenanceChange&) const = default;
    };
    [[nodiscard]] SustenanceChange SustenanceOf(const Sustenance& item);
    // The legendary effects missing from FO4's list of an item's mods, by star: it leaves out a slot that no recipe or
    // loose mod fills.
    [[nodiscard]] std::vector<StarredLine> UnlistedEffects(const std::vector<std::string>& names, const std::vector<Effect>& effects);
    [[nodiscard]] Card BuildCard(const CardInput& input);

    // FO4 ItemCard_Entry.PopulateEntry's text for a numeric value: cut, not rounded, to `precision` decimals (none when
    // precision is not positive), then "%" when shown as a percent.
    [[nodiscard]] std::string FormatStockValue(double value, int precision, bool percent);

    // Changes whenever anything the card displays from the menu's own data changes.
    [[nodiscard]] std::uint64_t SourceSignature(std::string_view title, const std::vector<SourceRow>& rows,
                                                const std::vector<std::string>& mods);

    using Translate = std::function<std::string(std::string_view)>;

    // FO4's damage-type frames (ItemCard_MultiEntry DamageIcons): 1 physical, 2 poison, 3 fire, 4 energy, 5 cryo,
    // 6 radiation. A weapon's physical damage gets the crosshair icon.
    [[nodiscard]] std::string_view DamageIcon(int damageType, bool weapon);
    // FO4's card labels in the card's own words; other $ keys go through the game's translation table.
    [[nodiscard]] std::string StatLabel(std::string_view key, const Translate& translate);
    void ApplyCard(fusionui::screens::Item& item, const Card& card, const Translate& translate, bool deltas = false);

    // BSButtonHintData's gamepad names ("Xenon_A", "Xenon_L2_Alt", ...) -> FUSIONUI_PAD_*; unknown -> FUSIONUI_PAD_COUNT.
    [[nodiscard]] std::uint32_t PadButton(std::string_view xenon);
    [[nodiscard]] std::string HintLabel(std::string_view key, const Translate& translate);
    // ExamineMenu.as's InspectModeButtons (PopulateButtonBar), in its order, with their PC key and gamepad button.
    struct InspectHintButton {
        std::string_view label, key, xenon;
    };
    inline constexpr std::array<InspectHintButton, 6> kInspectHintButtons{{{"$TAKE", "Enter", "Xenon_A"},
                                                                            {"$PREV", "W", "Xenon_L1"},
                                                                            {"$NEXT", "S", "Xenon_R1"},
                                                                            {"$ZOOM IN", "Wheel up", "Xenon_R2"},
                                                                            {"$ZOOM OUT", "Wheel down", "Xenon_L2"},
                                                                            {"$EXIT", "TAB", "Xenon_B"}}};

    struct StockInspectHint {
        std::string text, key;
        std::uint32_t pad = FUSIONUI_PAD_COUNT;
        bool enabled = true;
    };
    struct InspectHintText {
        std::uint32_t pad{};
        std::string key;
        std::string label;
        bool enabled{true};
        std::string provider, id;  // a provider's hint, or no provider and the stock button's label
        bool operator==(const InspectHintText&) const = default;
    };
    // The stock Inspect hints as ExamineMenu.as sets them: Take only for a featured item, Prev / Next not for a single
    // item, Exit not for a featured item. Used when no stock bar holds them: the menu hands them to ButtonBarMenu, which
    // the Pip-Boy's Inspect never fills.
    [[nodiscard]] std::vector<StockInspectHint> DefaultInspectHints(bool singleItem, bool featured);
    // Every stock hint in the stock order, with the added hints before $EXIT. A stock hint an added one
    // takes over (the same label: Rename) shows once, as the added one.
    [[nodiscard]] std::vector<InspectHintText> MergeInspectHints(const std::vector<StockInspectHint>& stock,
                                                                 const std::vector<InspectHintText>& added, const Translate& translate);
    // BSButtonHint's PCKey: the key with a ")" or "(" for its side of the bar.
    [[nodiscard]] inline std::string_view BareKey(std::string_view key) {
        if (key.ends_with(')')) key.remove_suffix(1);
        if (key.starts_with('(')) key.remove_prefix(1);
        return key;
    }
}
