#pragma once
#include "fusionui/IconKeys.h"
#include "fusionui/screens/CampBuild.h"
#include "hud/UiText.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <format>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace fusionhud::workshop {
    namespace camp = fusionui::screens::camp;

    // How many of FO4's own steps one notch moves a held object: one within FO4's reach, more beyond it, so a far reach
    // needs no more notches.
    constexpr float HoldStepScale(float distance, float stockReach, float reach) {
        return distance < stockReach || stockReach <= 0.0F || reach <= stockReach ? 1.0F : reach / stockReach;
    }

    // A menu that takes input (pauses, its own context or the cursor) over the workshop makes the menu step aside.
    // ButtonBarMenu never does: it carries WorkshopMenu's own redirected hints, and ButtonBarMenu::SetButtonHintData
    // gives it kUsesCursor for as long as it holds them.
    inline bool BlocksWorkshop(std::string_view menu, bool takesInput) {
        return takesInput && menu != "WorkshopMenu" && menu != "CursorMenu" && menu != "ButtonBarMenu";
    }
    // A question over the workshop (Fusion HUD draws these natively, as FusionUI modals over everything): it
    // takes the input, but the menu keeps drawing under it with the stock menu hidden. Stepping aside for one showed
    // the stock workshop behind the first-visit tutorial box.
    inline bool OnlyCoversWorkshop(std::string_view menu) {
        return menu == "MessageBoxMenu" || menu == "ExamineConfirmMenu" || menu == "Workshop_CaravanMenu" ||
               menu == "FUSIONUI_CursorMenu";
    }

    struct Presence {
        bool native{}, stockVisible{}, ownHints{};
    };
    constexpr Presence Present(bool blocked, bool providerHidden) {
        const bool aside = blocked || providerHidden;
        return {!aside, aside, !aside};
    }

    struct MaterialCounts {
        std::uint32_t available{}, required{};
    };

    inline std::string_view WithoutFont(std::string_view text) {
        if (!text.starts_with("<font")) return text;
        const auto start = text.find('>'), end = text.rfind("</font>");
        return start != std::string_view::npos && end != std::string_view::npos && end > start ? text.substr(start + 1, end - start - 1) : text;
    }

    // Stock counts are "<font color='#RRGGBB'>have/need</font>"; a "have" of 10,000 or more is written in thousands
    // with the sWorkshopThousandsAbbreviation suffix ("12K").
    inline std::optional<MaterialCounts> ParseMaterialCounts(std::string_view text) {
        text = WithoutFont(text);
        const auto slash = text.find('/');
        if (slash == std::string_view::npos) return {};
        const auto number = [](std::string_view value, bool thousands) -> std::optional<std::uint32_t> {
            while (!value.empty() && value.front() == ' ') value.remove_prefix(1);
            while (!value.empty() && value.back() == ' ') value.remove_suffix(1);
            std::uint32_t parsed{};
            const auto result = std::from_chars(value.data(), value.data() + value.size(), parsed);
            if (result.ec != std::errc{} || result.ptr == value.data()) return {};
            const std::string_view suffix(result.ptr, static_cast<std::size_t>(value.data() + value.size() - result.ptr));
            if (suffix.empty()) return parsed;
            if (!thousands || suffix.find_first_of("0123456789 ") != std::string_view::npos || parsed > UINT32_MAX / 1000) return {};
            return parsed * 1000;
        };
        const auto available = number(text.substr(0, slash), true), required = number(text.substr(slash + 1), false);
        return available && required ? std::optional(MaterialCounts{*available, *required}) : std::nullopt;
    }

    inline std::string MaterialName(std::string_view text) { return std::string(WithoutFont(text)); }

    // The object's property-sheet values the stock UpdateRequirements puts on its card.
    struct Ratings {
        float powerRequired{}, powerGenerated{}, food{}, water{}, safety{}, happiness{};
    };

    inline std::string RatingText(float value) {
        const auto tenths = std::lround(value * 10);
        return tenths % 10 ? std::format("{}.{}", tenths / 10, tenths % 10) : std::to_string(tenths / 10);
    }

    // The stock card truncates power to an integer.
    inline std::uint32_t PowerRequired(const Ratings& ratings) {
        return ratings.powerRequired >= 1 ? static_cast<std::uint32_t>(ratings.powerRequired) : 0;
    }

    struct ProducedRow {
        std::string_view setting;  // the game setting naming the rating (sWorkshopRatingFood)
        std::string amount;
        bool power{};
        bool operator==(const ProducedRow&) const = default;
    };

    inline std::vector<ProducedRow> ProducedRows(const Ratings& ratings) {
        const std::tuple<std::string_view, float> rows[]{{"sWorkshopRatingPower", ratings.powerGenerated}, {"sWorkshopRatingFood", ratings.food},
                                                         {"sWorkshopRatingWater", ratings.water}, {"sWorkshopRatingSafety", ratings.safety},
                                                         {"sWorkshopRatingHappiness", ratings.happiness}};
        std::vector<ProducedRow> result;
        for (const auto& [setting, value] : rows)
            if (value > 0 && RatingText(value) != "0") result.push_back({setting, RatingText(value), setting == "sWorkshopRatingPower"});
        return result;
    }

    struct TagComponent {
        bool tagged{};
        std::uint32_t available{}, required{};
    };
    enum class TagAction { None, Tag, Untag };

    // FO4's WorkshopMenu::ShouldShowTagForSearch: the first component that is tagged or short decides; a tagged one
    // untags the recipe, a short one tags it.
    inline TagAction NextTagAction(std::span<const TagComponent> components) {
        for (const auto& component : components) {
            if (component.tagged) return TagAction::Untag;
            if (component.available < component.required) return TagAction::Tag;
        }
        return TagAction::None;
    }

    inline bool ShouldToggle(TagAction action, const TagComponent& component) {
        switch (action) {
            case TagAction::Tag: return !component.tagged && component.available < component.required;
            case TagAction::Untag: return component.tagged;
            case TagAction::None: return false;
        }
        return false;
    }

    // The values are the Options rows' order of meaning, not their order on screen.
    enum class Filter : std::uint32_t { All, Learned, Buildable, Unknown };

    struct RecipeFacts {
        bool learned{true}, buildable{}, affordabilityKnown{}, placementSupported{true};
    };

    inline bool MatchesFilter(const RecipeFacts& recipe, Filter filter) {
        switch (filter) {
            case Filter::All: return true;
            case Filter::Learned: return recipe.learned;
            case Filter::Buildable: return recipe.placementSupported && recipe.affordabilityKnown && recipe.buildable;
            case Filter::Unknown: return !recipe.learned;
        }
        return false;
    }

    inline camp::TileState StateOf(const RecipeFacts& recipe) {
        if (!recipe.learned) return camp::TileState::Locked;
        if (!recipe.placementSupported) return camp::TileState::Unavailable;
        return recipe.affordabilityKnown && !recipe.buildable ? camp::TileState::MissingMaterials : camp::TileState::Buildable;
    }

    struct RecipeGroup {
        std::size_t lead{};
        std::vector<std::size_t> members;
    };
    inline std::vector<RecipeGroup> GroupRecipes(std::span<const std::uintptr_t> keys) {
        std::vector<RecipeGroup> groups;
        std::unordered_map<std::uintptr_t, std::size_t> groupOf;
        for (std::size_t i = 0; i < keys.size(); ++i) {
            if (keys[i])
                if (const auto [found, fresh] = groupOf.try_emplace(keys[i], groups.size()); !fresh) {
                    groups[found->second].members.push_back(i);
                    continue;
                }
            groups.push_back({i, {i}});
        }
        return groups;
    }

    enum class PlacementStep { Keep, Toggle, Recreate };

    // The stock CheckAndSetItemForPlacement toggles edit mode relative to the current one, so a pick compares the mode
    // it needs (new-item when placeable) with the engine's and toggles only on a mismatch.
    inline PlacementStep PlacementFor(bool placeable, bool editMode) {
        return placeable == editMode ? PlacementStep::Toggle : placeable ? PlacementStep::Recreate : PlacementStep::Keep;
    }

    // The fusionui category icon of a Fallout4.esm root category keyword (a root sub-menu's node takes its form list's
    // first keyword, WorkshopMenuMain 106DA2); the icon set has no Cages, Raider or Creation Club icon, so those take the
    // nearest one.
    inline std::string CategoryIconKey(std::uint32_t fallout4Keyword) {
        static constexpr std::pair<std::uint32_t, std::string_view> kIcons[]{
            {0x05B0C6, "camp.category.structures"}, {0x22F107, "camp.category.furniture"}, {0x06D5A3, "camp.category.decor"},
            {0x05B0C4, "camp.category.power"},      {0x118F63, "camp.category.defense"},   {0x05B0C5, "camp.category.resources"},
            {0x1102F9, "camp.category.crafting"},   {0x11FBD3, "camp.category.quest"},     {0x12E2C7, "camp.category.crafting"},
            {0x249E4E, "camp.category.dwellers"},   {0x24A00A, "camp.category.defense"},   {0x24A0DD, "camp.category.fo1st"}};
        const auto found = std::ranges::find(kIcons, fallout4Keyword, &std::pair<std::uint32_t, std::string_view>::first);
        return std::string(found != std::end(kIcons) ? found->second : "camp.category.misc");
    }

    // A mod's root category: one of the category icons, picked from its keyword's EditorID (or FormKey) so the same
    // category keeps its icon across loads and load orders. Misc ("...") is left out: it read as a missing icon.
    inline std::string ModdedCategoryIcon(std::string_view seed) {
        static constexpr std::string_view kPool[]{
            "camp.category.structures", "camp.category.floors",   "camp.category.walls",     "camp.category.doors",
            "camp.category.roofs",      "camp.category.stairs",   "camp.category.furniture", "camp.category.decor",
            "camp.category.lights",     "camp.category.power",    "camp.category.resources", "camp.category.defense",
            "camp.category.crafting",   "camp.category.containers", "camp.category.camp",    "camp.category.walldecor",
            "camp.category.wallpapers", "camp.category.quest",    "camp.category.dwellers"};
        std::uint32_t hash = 2166136261U;
        for (const unsigned char c : seed) hash = (hash ^ static_cast<unsigned char>(std::tolower(c))) * 16777619U;
        return std::string(kPool[hash % std::size(kPool)]);
    }

    // A WorkshopIcons key this FusionFramework has no glyph for (a newer key on an older framework) would draw "?".
    inline bool KnownIconKey(std::string_view key) {
        return std::ranges::any_of(fusionui::icons::kFallbacks, [&](const auto& entry) { return entry.key == key; });
    }

    // WorkshopIcons/*.json: {"<keyword EditorID or ObjectID:Plugin>": "<fusionui icon key>"}, keys case-blind.
    inline void ReadCategoryIcons(const nlohmann::json& file, std::unordered_map<std::string, std::string>& icons) {
        if (!file.is_object()) return;
        for (const auto& [key, icon] : file.items()) {
            if (!icon.is_string() || icon.get_ref<const std::string&>().empty()) continue;
            std::string lower(key);
            for (auto& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            icons[lower] = icon.get<std::string>();
        }
    }

    // The button that answered a window over the workshop (pad A, Enter, E, a click) may close it on its press; the
    // rest of that press (a press handled after the close, its held repeats, its release) would build or select.
    struct CloseGuard {
        bool armed{};
        void Arm() { armed = true; }
        // True while the closing press still owes events; a new press after 0.25 s, or anything after 1 s, is the player's.
        bool Swallow(bool closingKey, bool pressed, float heldSeconds, float sinceArm) {
            if (!armed) return false;
            if (sinceArm > 1.0F) return armed = false;
            if (!closingKey) return false;
            if (!pressed) {
                armed = false;
                return true;
            }
            if (heldSeconds > 0.0F || sinceArm < 0.25F) return true;
            return armed = false;
        }
    };

    // Left-stick menu steps are not used (the stick walks); held arrows and the D-pad repeat.
    struct Repeat {
        float next{};
        bool Step(bool justPressed, float heldSeconds) {
            if (justPressed) {
                next = 0.4F;
                return true;
            }
            if (heldSeconds < next) return false;
            next = heldSeconds + 0.1F;
            return true;
        }
    };

    struct CategoryKey {
        enum class Kind { Folder, Edit, Provider } kind{Kind::Folder};
        std::vector<std::uint32_t> path;
        std::string provider, id;
        bool operator==(const CategoryKey&) const = default;
    };

    inline constexpr std::uint32_t kNoEntry = UINT32_MAX;

    struct TileKey {
        std::uint32_t entry{kNoEntry};
        std::string id;  // provider tile id; empty for an engine recipe
        bool operator==(const TileKey&) const = default;
    };

    struct SubCategory {
        CategoryKey key;
        std::string label;
        CategoryKey firstChild;  // empty path: a folder of recipes
    };

    struct Category {
        CategoryKey key;
        std::string label, icon;
        std::vector<SubCategory> subs;
        bool enabled{true};
    };

    // A tab's folders nest (build mods go eight deep and repeat names such as Walls in every set), so only the folders
    // beside the open one are listed, under the folder that holds them. `tab` lists every folder below it, in tree order.
    inline Category LevelOf(const Category& tab, const CategoryKey& open) {
        const auto below = [](const std::vector<std::uint32_t>& path, const std::vector<std::uint32_t>& folder) {
            return path.size() == folder.size() + 1 && std::equal(folder.begin(), folder.end(), path.begin());
        };
        Category level{.key = tab.key, .label = tab.label, .icon = tab.icon, .enabled = tab.enabled};
        const auto& root = tab.key.path;
        if (open.kind == CategoryKey::Kind::Folder && open.path.size() > root.size() + 1 && std::equal(root.begin(), root.end(), open.path.begin())) {
            level.key.path.assign(open.path.begin(), open.path.end() - 1);
            if (const auto parent = std::ranges::find(tab.subs, level.key, &SubCategory::key); parent != tab.subs.end())
                level.label = "< " + parent->label;
        }
        for (auto sub = tab.subs.begin(); sub != tab.subs.end(); ++sub) {
            if (!below(sub->key.path, level.key.path)) continue;
            level.subs.push_back({sub->key, sub->label, {}});
            if (const auto child = std::next(sub); child != tab.subs.end() && below(child->key.path, sub->key.path)) {
                level.subs.back().firstChild = child->key;
                level.subs.back().label += " >";
            }
        }
        return level;
    }

    struct Tile {
        TileKey key;
        std::string label;
        ImTextureID thumbnail{};  // an engine texture loaded on the UI thread
        std::string thumbnailFile;
        camp::TileState state{camp::TileState::Buildable};
        std::string action;  // a provider tile's accept label; empty "Select"
        std::vector<Tile> variants;
        std::string group;
    };

    // A grouped tile stands for all of its variants: with the first one's state it showed missing materials while another
    // variant could be built, from storage or at a cost of its own.
    inline camp::TileState GroupState(std::span<const Tile> variants) {
        const bool buildable = std::ranges::any_of(variants, [](const Tile& tile) { return tile.state == camp::TileState::Buildable; });
        return buildable ? camp::TileState::Buildable : variants.front().state;
    }

    struct Hint {
        std::string provider, id, event, key, gamepad, label;
        std::uint32_t keyboard{};
        bool enabled{};
        bool operator==(const Hint&) const = default;
    };

    struct Keys {
        std::string accept, cancel, mode, x, y, navigate, categories, tag, options, exit;
    };
    // The stock keys win: Tag for Search is the stock RB / Q and Exit the stock Select / ESC, so the Build / Modify
    // switch moves off RB / Q to R3 / M, which no WorkshopMenu button uses. On a pad the build camera holds Back and the
    // stock Scrap holds X, so B (which backs out of the menu) exits and Y opens Options.
    inline Keys DefaultKeys(bool gamepad) {
        if (gamepad) return {"A", "B", "RS", "X", "Y", "LS", "LB", "RB", "Y", "B"};
        return {"E", "TAB", "M", "R", "SPACE", "Arrows", "Z/C", "Q", "X", "ESC"};
    }

    // The hint for "Navigate": the arrows, and the movement keys (forward, left, back, right) held with the modifier.
    // Keys whose names don't read as one word leave the arrows alone.
    inline std::string NavigateKeys(const std::string& modifier, const std::array<std::string, 4>& movement) {
        std::string word;
        for (const auto& key : movement) {
            if (key.size() != 1) return "Arrows";
            word += key;
        }
        return modifier.empty() ? "Arrows" : "Arrows / " + modifier + "+" + word;
    }

    // WorkshopMenu's buttons (Workshop.as): A, B, X, Y, RB and Exit, each relabelled by SetButtonText.
    enum class Slot { A, B, X, Y, RB, Exit };
    inline std::optional<Slot> StockSlot(std::string_view label) {
        static constexpr std::pair<std::string_view, Slot> kLabels[]{
            {"$Place", Slot::A},         {"$BUILD", Slot::A},          {"$PLACE", Slot::A},           {"$REPAIR", Slot::A},
            {"$Select", Slot::A},        {"$WNPC_Command", Slot::A},   {"$Assign", Slot::A},          {"$Go", Slot::A},
            {"$CANCEL", Slot::B},        {"$STORE", Slot::B},          {"$Delete", Slot::X},          {"$SCRAP", Slot::X},
            {"$WNPC_Move", Slot::X},     {"$ATTACH WIRE", Slot::Y},    {"$CONNECT INPUT", Slot::Y},   {"$CONNECT OUTPUT", Slot::Y},
            {"$WNPC_Caravan", Slot::RB}, {"$TAG FOR SEARCH", Slot::RB}, {"$EXIT", Slot::Exit}};
        const auto found = std::ranges::find(kLabels, label, &std::pair<std::string_view, Slot>::first);
        return found != std::end(kLabels) ? std::optional{found->second} : std::nullopt;
    }
    // The slot's Xenon button, as the stock BSButtonHintData names it.
    inline std::string_view PadName(Slot slot) {
        static constexpr std::string_view kPads[]{"A", "B", "X", "Y", "RB", "Back"};
        return kPads[static_cast<std::size_t>(slot)];
    }
    inline std::optional<Slot> SlotOfEvent(std::string_view event) {
        if (event == "Accept" || event == "Activate") return Slot::A;
        if (event == "Cancel") return Slot::B;
        if (event == "XButton") return Slot::X;
        if (event == "YButton") return Slot::Y;
        if (event == "RShoulder") return Slot::RB;
        if (event == "CloseMenu") return Slot::Exit;
        return std::nullopt;
    }

    struct StockButton {
        Slot slot{};
        std::string label, key;
        bool enabled{};
        bool operator==(const StockButton&) const = default;
    };

    // Who answers a stock button's event. The stock menu does what its bar shows, except Exit, Build's A / B / RB
    // (Fusion HUD places, backs out and tags the same way, through its own catalog) and Modify's own buttons (below).
    // Buttons only FO4 has, in Build as in Modify: settler Command / Move / Assign / Go, Supply Line and Connect
    // Input / Output. The rest of Modify is Fusion HUD's bar (Q Build, E move, R store / scrap, Y wire, TAB cancel).
    inline bool StockOnly(std::string_view label) {
        static constexpr std::string_view kLabels[]{"$WNPC_Command", "$WNPC_Move", "$WNPC_Caravan", "$Assign", "$Go",
                                                    "$CONNECT INPUT", "$CONNECT OUTPUT"};
        return std::ranges::find(kLabels, label) != std::end(kLabels);
    }
    inline const StockButton* StockOnlyButton(std::span<const StockButton> stock, Slot slot) {
        const auto button = std::ranges::find(stock, slot, &StockButton::slot);
        return button != stock.end() && StockOnly(button->label) ? &*button : nullptr;
    }
    // A settler is under command: the stock A is Assign or Go, whatever is in view.
    inline bool Commanding(std::span<const StockButton> stock) {
        const auto* accept = StockOnlyButton(stock, Slot::A);
        return accept && (accept->label == "$Assign" || accept->label == "$Go");
    }
    enum class Route { Ours, Stock, Swallow };
    // `editing`: anywhere in Modify (Edit and the providers' Lock / Blueprint / Replace), where only the stock-only
    // buttons are the stock menu's; in Build the stock X / Y (Scrap, Connect) are too. B is the stock menu's only to end
    // a command, which ours would leave the workshop over.
    inline Route RouteOf(std::span<const StockButton> stock, bool editing, Slot slot) {
        const auto button = std::ranges::find(stock, slot, &StockButton::slot);
        if (button == stock.end() || slot == Slot::Exit) return Route::Ours;
        const bool stockOwns = StockOnly(button->label) || (slot == Slot::B && Commanding(stock)) ||
                               (!editing && (slot == Slot::X || slot == Slot::Y));
        if (!stockOwns) return Route::Ours;
        return button->enabled ? Route::Stock : Route::Swallow;
    }

    struct Settlement {
        float people{}, food{}, water{}, power{}, defense{}, beds{}, happiness{}, happinessTarget{};
        float robots{};  // part of people, but they neither eat, drink nor sleep
    };

    struct MenuData {
        bool modify{};
        CategoryKey open;
        bool providerCategory{};
        std::vector<Category> categories;
        std::vector<Tile> items;
        TileKey selected;
        camp::Card card;
        bool cardExpandable{};
        float budget{}, budgetStored{}, blueprintBudget{-1};
        std::optional<Settlement> settlement;  // none at a C.A.M.P.
        std::string message;
        bool canBuild{};
        bool target{}, holding{}, wire{}, canWire{}, canRepair{};
        std::uint32_t scenery{};
        bool cyclesPlacement{};  // R / X switch the placement mode of the held object, not Scrap
        std::string placement;   // the placement mode's name; empty without the placement modes
        std::string targetName;
        Filter filter{Filter::All};
        bool passInput{}, cameraDot{}, hostHints{true};
        std::array<std::string, 2> help;
        std::vector<Hint> hints;
        std::vector<StockButton> stock;  // the stock bar's shown buttons in its order; empty while it can't be read
        std::string listTitle;
        std::vector<std::string> list;
        bool gamepad{};
        bool modifyOnQ{};  // [Workshop] bModifyOnQ: on the keyboard Q switches Build / Modify and the mode key tags
        Keys keys = DefaultKeys(false);
        std::unordered_map<std::string, std::string> labels;
        // Clean Workshop: offered in Options at a settlement while nothing is out; its question while it waits for an answer.
        bool canClean{};
        std::string cleanQuestion;

        std::string Label(std::string_view key, std::string_view english) const {
            const auto found = labels.find(std::string(key));
            return found != labels.end() && !found->second.empty() && found->second != key ? found->second : std::string(english);
        }
        bool Editing() const { return modify && open.kind == CategoryKey::Kind::Edit; }
        // Q / RB switches Build / Modify in Modify, and in Build with modifyOnQ, unless a settler's Supply Line holds it.
        bool ModeOnTagKey() const { return (Editing() || (modifyOnQ && !gamepad)) && !StockOnlyButton(stock, Slot::RB); }
        bool CanScrapScenery() const {
            return scenery && Editing() && !target && !holding && !wire && !passInput && hostHints && list.empty() &&
                   std::ranges::find(stock, Slot::X, &StockButton::slot) == stock.end() &&
                   std::ranges::none_of(hints, [](const Hint& hint) { return hint.event == "XButton"; });
        }
        // The stock Modify bar offers STORE only for what can be stored; settlement clutter (ruined houses, debris) is
        // scrap-only there.
        bool CanStore() const { return std::ranges::find(stock, std::string_view{"$STORE"}, &StockButton::label) != stock.end(); }
    };

    enum class Key { Up, Down, Left, Right, Accept, Cancel, Mode, PreviousCategory, NextCategory, X, Y, Options, Tag, Close };

    // The movement keys' direction in the menu while FO4's AlternateControlsKey is held, by their bound user event.
    inline std::optional<Key> MovementDirection(std::string_view event) {
        if (event == "Forward") return Key::Up;
        if (event == "Back") return Key::Down;
        if (event == "StrafeLeft") return Key::Left;
        if (event == "StrafeRight") return Key::Right;
        return std::nullopt;
    }

    struct Request {
        enum class Act {
            Exit, Mode, Category, Select, Place, Activate, Filter, Tag, ListAccept, ListCancel,
            // ModifyScrap comes only from the scrap confirm panel (FO4 asks before it scraps).
            ModifyAccept, ModifyRepair, ModifyWire, ModifyStore, ModifyScrap, ModifyCancel, Placement,
            // CleanStart comes only from the clean's own question, whose first answer is No.
            CleanAsk, CleanStart, ScrapScenery
        } act{};
        CategoryKey category;
        TileKey tile;
        std::uint32_t value{};
        bool operator==(const Request&) const = default;
    };
    using Act = Request::Act;

    enum class Panel { None, Options, StoreScrap, Clean };

    struct UiState {
        camp::NavState nav;
        Panel panel{Panel::None};
        std::uint32_t scenery{};
        int panelRow{}, listRow{};
        bool variantsMinimized{};
        bool cardExpanded{};
        float cardScroll{};
        float cardScrollLimit{std::numeric_limits<float>::max()};
        fusionui::core::camp::NavShape layout;
    };

    struct Option {
        std::string label;
        enum class Kind { Filter, ToggleVariants, ExpandCard, Scrap, Store, Close, Placement, Clean, CleanConfirm } kind{};
        std::uint32_t value{};
        bool enabled{true};
    };

    namespace detail {
        inline fusionui::core::camp::NavShape Shape(const MenuData& data, const UiState& ui) {
            auto shape = ui.layout;
            shape.subCounts.clear();
            for (const auto& category : data.categories) shape.subCounts.push_back(static_cast<int>(category.subs.size()));
            if (shape.subRows.size() != data.categories.size()) shape.subRows.clear();
            else
                for (std::size_t i = 0; i < data.categories.size(); ++i)
                    if (shape.subRows[i].size() != data.categories[i].subs.size()) shape.subRows[i].clear();
            shape.items = static_cast<int>(data.items.size());
            const auto item = static_cast<std::size_t>(ui.nav.item);
            shape.variants = item < data.items.size() ? static_cast<int>(data.items[item].variants.size()) : 0;
            if (ui.variantsMinimized) shape.visibleVariantRows = 1;
            shape.selectedToTop = !data.modify;
            return shape;
        }

        inline const Tile* Focused(const MenuData& data, const UiState& ui) {
            const auto index = static_cast<std::size_t>(ui.nav.item);
            return ui.nav.focus != camp::Focus::Categories && index < data.items.size() ? &data.items[index] : nullptr;
        }

        inline std::vector<Request> Accept(const MenuData& data, const Tile& tile) {
            if (tile.key.id.empty() || tile.key.entry != kNoEntry) {
                if (data.modify) return {};
                return {{.act = Act::Place, .tile = tile.key}};
            }
            if (tile.state != camp::TileState::Buildable) return {};
            return {{.act = Act::Activate, .tile = tile.key}};
        }

        inline std::vector<Request> Navigate(const MenuData& data, UiState& ui, Key key) {
            fusionui::core::camp::NavInput input;
            switch (key) {
                case Key::Up: input.dy = -1; break;
                case Key::Down: input.dy = 1; break;
                case Key::Left: input.dx = -1; break;
                case Key::Right: input.dx = 1; break;
                case Key::Accept: input.accept = true; break;
                case Key::Cancel: input.cancel = true; break;
                case Key::PreviousCategory: input.cycle = -1; break;
                case Key::NextCategory: input.cycle = 1; break;
                default: return {};
            }
            const auto shape = Shape(data, ui);
            const bool enter = input.accept || (shape.horizontalStrips ? input.dy < 0 : input.dx > 0);
            if (enter && ui.nav.focus == camp::Focus::Categories && ui.nav.sub >= 0) {
                const auto& sub = data.categories[static_cast<std::size_t>(ui.nav.category)].subs[static_cast<std::size_t>(ui.nav.sub)];
                if (!sub.firstChild.path.empty()) {
                    ui.nav.item = ui.nav.firstItem = 0;
                    return {{.act = Act::Category, .category = sub.firstChild}};
                }
            }
            const auto step = fusionui::core::camp::Step(ui.nav, shape, input);
            ui.nav = step.state;
            if (step.back) return {{.act = Act::Exit}};
            if (step.categoryChanged) {
                const auto& category = data.categories[static_cast<std::size_t>(ui.nav.category)];
                return {{.act = Act::Category,
                         .category = ui.nav.sub >= 0 ? category.subs[static_cast<std::size_t>(ui.nav.sub)].key : category.key}};
            }
            const auto* tile = Focused(data, ui);
            if (step.itemChanged && tile) return {{.act = Act::Select, .tile = tile->key}};
            if (step.variantChanged && tile) {
                const auto variant = static_cast<std::size_t>(ui.nav.variant);
                if (variant < tile->variants.size()) return {{.act = Act::Select, .tile = tile->variants[variant].key}};
            }
            if (step.activate && tile) {
                const auto variant = static_cast<std::size_t>(ui.nav.variant);
                return Accept(data, variant < tile->variants.size() ? tile->variants[variant] : *tile);
            }
            return {};
        }
    }

    inline std::vector<Option> PanelOptions(const MenuData& data, const UiState& ui, Panel panel) {
        // One store / scrap question; picking Scrap is the confirmation FO4 asks for. Asked in the workshop's own
        // panel: a MessageBoxMenu over WorkshopMenu made the stock menu take over.
        if (panel == Panel::StoreScrap) {
            if (ui.scenery) {
                if (data.scenery != ui.scenery || !data.CanScrapScenery()) return {};
            } else if (!data.Editing() || !data.target || data.wire) return {};
            const auto scrap = data.Label("$SCRAP", "Scrap");
            std::vector<Option> options{{data.targetName.empty() ? scrap : std::format("{} {}", scrap, data.targetName), Option::Kind::Scrap}};
            if (!ui.scenery && data.CanStore()) options.push_back({data.Label("$STORE", "Store"), Option::Kind::Store});
            options.push_back({data.Label("$CANCEL", "Cancel"), Option::Kind::Close});
            return options;
        }
        if (panel == Panel::Clean) {
            if (data.cleanQuestion.empty()) return {};
            return {{fusionhud::i18n::Text("$FusionHUD_No", "No"), Option::Kind::Close}, {fusionhud::i18n::Text("$FusionHUD_Yes", "Yes"), Option::Kind::CleanConfirm}};
        }
        if (panel != Panel::Options) return {};
        const Option clean{fusionhud::i18n::Text("$FusionHUD_CleanWorkshop", "Clean Workshop"), Option::Kind::Clean};
        const Option expand{fusionhud::i18n::Text("$FusionHUD_ExpandInfoCard", "Expand Info Card"), Option::Kind::ExpandCard, 0, !data.card.name.empty() && data.cardExpandable};
        std::vector<Option> options;
        if (!data.placement.empty())
            options.push_back({std::vformat(fusionhud::i18n::Text("$FusionHUD_PlacementNotice", "Placement: {}"), std::make_format_args(data.placement)),
                               Option::Kind::Placement});
        // Modify has no recipes to filter; OPTIONS stays for the card and the placement mode.
        if (data.modify) {
            options.push_back(expand);
            if (data.canClean) options.push_back(clean);
            return options;
        }
        const auto filter = [&](Filter value, std::string label, std::string offLabel) {
            const bool on = data.filter == value;
            return Option{on ? std::move(offLabel) : std::move(label), Option::Kind::Filter,
                          static_cast<std::uint32_t>(on ? Filter::All : value)};
        };
        options.insert(options.end(), {filter(Filter::Buildable, fusionhud::i18n::Text("$FusionHUD_FilterBuildable", "Filter Buildable"),
                       fusionhud::i18n::Text("$FusionHUD_FilterBuildableOff", "Disable Filter Buildable")),
                filter(Filter::Unknown, fusionhud::i18n::Text("$FusionHUD_FilterUnlockable", "Filter Unlockable"),
                       fusionhud::i18n::Text("$FusionHUD_FilterUnlockableOff", "Disable Filter Unlockable")),
                filter(Filter::Learned, fusionhud::i18n::Text("$FusionHUD_FilterKnown", "Filter Known"),
                       fusionhud::i18n::Text("$FusionHUD_FilterKnownOff", "Disable Filter Known")),
                {ui.variantsMinimized ? fusionhud::i18n::Text("$FusionHUD_MaximizeVariants", "Maximize Variants")
                                      : fusionhud::i18n::Text("$FusionHUD_MinimizeVariants", "Minimize Variants"),
                 Option::Kind::ToggleVariants},
                expand});
        if (data.canClean) options.push_back(clean);
        return options;
    }

    inline void Sync(UiState& ui, const MenuData& data) {
        auto& nav = ui.nav;
        for (int c = 0; c < static_cast<int>(data.categories.size()); ++c) {
            const auto& category = data.categories[static_cast<std::size_t>(c)];
            int sub = category.key == data.open ? -1 : -2;
            for (int s = 0; sub == -2 && s < static_cast<int>(category.subs.size()); ++s)
                if (category.subs[static_cast<std::size_t>(s)].key == data.open) sub = s;
            if (sub == -2) continue;
            if (nav.category != c || nav.sub != sub) {
                nav.category = c;
                nav.sub = sub;
                nav.item = nav.firstItem = 0;
            }
            break;
        }
        for (std::size_t i = 0; i < data.items.size(); ++i) {
            const auto& tile = data.items[i];
            const auto variant = std::ranges::find(tile.variants, data.selected, &Tile::key);
            if (tile.key != data.selected && variant == tile.variants.end()) continue;
            nav.item = static_cast<int>(i);
            nav.variant = variant == tile.variants.end() ? 0 : static_cast<int>(variant - tile.variants.begin());
            break;
        }
        nav = fusionui::core::camp::Step(nav, detail::Shape(data, ui), {}).state;
        if (ui.panel != Panel::None && PanelOptions(data, ui, ui.panel).empty()) ui.panel = Panel::None;
        if (data.card.name.empty() || data.modify) ui.cardExpanded = false;
        if (!ui.cardExpanded) ui.cardScroll = 0;
        ui.listRow = data.list.empty() ? 0 : std::clamp(ui.listRow, 0, static_cast<int>(data.list.size()) - 1);
    }

    // The build camera flies on the sticks and D-pad, so the item bar can't be reached; the keys that need no bar stay ours.
    inline bool FlyModeKey(Key key, bool editing) {
        if (key == Key::Mode || key == Key::Cancel) return true;
        return editing && (key == Key::Accept || key == Key::X || key == Key::Y || key == Key::Tag || key == Key::Options);
    }

    inline std::vector<Request> Press(const MenuData& data, UiState& ui, Key key) {
        using detail::Navigate;
        const bool direction = key == Key::Up || key == Key::Down || key == Key::Left || key == Key::Right;
        if (!data.list.empty()) {
            const int rows = static_cast<int>(data.list.size());
            if (key == Key::Up || key == Key::Down) ui.listRow = (ui.listRow + (key == Key::Up ? rows - 1 : 1)) % rows;
            else if (key == Key::Accept) return {{.act = Act::ListAccept, .value = static_cast<std::uint32_t>(ui.listRow)}};
            else if (key == Key::Cancel || key == Key::Close) return {{.act = Act::ListCancel}};
            return {};
        }
        if (ui.panel != Panel::None) {
            const auto options = PanelOptions(data, ui, ui.panel);
            const int count = static_cast<int>(options.size());
            if (key == Key::Up || key == Key::Down) {
                if (count) ui.panelRow = (ui.panelRow + (key == Key::Up ? count - 1 : 1)) % count;
                return {};
            }
            if (key == Key::Cancel || key == Key::X || key == Key::Options || key == Key::Close) {
                ui.panel = Panel::None;
                return {};
            }
            if (key != Key::Accept || ui.panelRow >= count) return {};
            const auto& option = options[static_cast<std::size_t>(ui.panelRow)];
            // An option that can't act (Expand Info Card on a card that fits) stays listed and does nothing.
            if (!option.enabled) return {};
            // The panel stays open so the mode can be stepped on to the one wanted.
            if (option.kind == Option::Kind::Placement) return {{.act = Act::Placement}};
            ui.panel = Panel::None;
            switch (option.kind) {
                case Option::Kind::ToggleVariants:
                    ui.variantsMinimized = !ui.variantsMinimized;
                    ui.nav = fusionui::core::camp::Step(ui.nav, detail::Shape(data, ui), {}).state;
                    return {};
                case Option::Kind::ExpandCard:
                    ui.cardExpanded = !ui.cardExpanded;
                    ui.cardScroll = 0;
                    return {};
                case Option::Kind::Filter: return {{.act = Act::Filter, .value = option.value}};
                case Option::Kind::Scrap:
                    if (ui.scenery) return {{.act = Act::ScrapScenery, .value = ui.scenery}};
                    return {{.act = Act::ModifyScrap}};
                case Option::Kind::Close: return {};
                case Option::Kind::Store: return {{.act = Act::ModifyStore}};
                case Option::Kind::Placement: return {};
                case Option::Kind::Clean: return {{.act = Act::CleanAsk}};
                case Option::Kind::CleanConfirm: return {{.act = Act::CleanStart}};
            }
            return {};
        }
        if (key == Key::Close) return {{.act = Act::Exit}};
        if (key == Key::X && data.CanScrapScenery()) {
            ui.scenery = data.scenery;
            ui.panel = Panel::StoreScrap;
            ui.panelRow = 0;
            return {};
        }
        // Fly mode can't reach Build's strips: B puts a ghost away (back to the categories), then exits.
        if (data.passInput && !data.modify && key == Key::Cancel) {
            if (ui.nav.focus == camp::Focus::Categories) return {{.act = Act::Exit}};
            ui.nav.focus = camp::Focus::Categories;
            return {};
        }
        if (ui.cardExpanded && (key == Key::Up || key == Key::Down)) {
            // The expanded card takes the arrows for its scrollbar.
            ui.cardScroll = std::clamp(ui.cardScroll + (key == Key::Up ? -25.0F : 25.0F), 0.0F, std::max(0.0F, ui.cardScrollLimit));
            return {};
        }
        if (ui.cardExpanded && key == Key::Cancel) {
            ui.cardExpanded = false;
            ui.cardScroll = 0;
            return {};
        }
        if (key == Key::Mode) return {{.act = Act::Mode, .value = data.modify ? 0U : 1U}};
        if (key == Key::PreviousCategory || key == Key::NextCategory) return data.holding ? std::vector<Request>{} : Navigate(data, ui, key);
        if (data.Editing()) {
            if (direction) return data.holding ? std::vector<Request>{} : Navigate(data, ui, key);
            switch (key) {
                case Key::Accept:
                    return data.target ? std::vector<Request>{{.act = data.canRepair ? Act::ModifyRepair : Act::ModifyAccept}} : std::vector<Request>{};
                case Key::Y:
                    if (!data.target) return {};
                    if (data.wire) return {{.act = Act::ModifyAccept}};
                    return data.canWire ? std::vector<Request>{{.act = Act::ModifyWire}} : std::vector<Request>{};
                case Key::X:
                    ui.scenery = 0;
                    if (!PanelOptions(data, ui, Panel::StoreScrap).empty()) {
                        ui.panel = Panel::StoreScrap;
                        ui.panelRow = 0;
                    }
                    return {};
                case Key::Tag: return data.target && !data.wire ? std::vector<Request>{{.act = Act::Tag}} : std::vector<Request>{};
                case Key::Options:
                    if (!PanelOptions(data, ui, Panel::Options).empty()) {
                        ui.panel = Panel::Options;
                        ui.panelRow = 0;
                    }
                    return {};
                case Key::Cancel:
                    // FO4's Cancel never leaves the workshop over an object; on a pad it is the only exit, so it still
                    // exits with nothing in view.
                    if (data.holding) return {{.act = Act::ModifyCancel}};
                    return data.target ? std::vector<Request>{} : std::vector<Request>{{.act = Act::Exit}};
                default: return {};
            }
        }
        if (data.modify) {
            if (direction || key == Key::Accept || key == Key::Cancel) return Navigate(data, ui, key);
            return {};
        }
        if (key == Key::Tag) {
            const auto* tile = detail::Focused(data, ui);
            if (!tile && data.selected.entry == kNoEntry) return {};
            return {{.act = Act::Tag}};
        }
        // Y only arrives here from a pad (SPACE is Jump), and only while the stock bar has no Y. The keyboard's X (R) is the
        // placement mode key, never Options; a pad's X still reaches Options when the stock bar holds Y.
        if ((key == Key::X && data.gamepad) || key == Key::Y || key == Key::Options) {
            if (!PanelOptions(data, ui, Panel::Options).empty()) {
                ui.panel = Panel::Options;
                ui.panelRow = 0;
            }
            return {};
        }
        return Navigate(data, ui, key);
    }

    // The enabled provider hint a released key belongs to: by its workshop user event, its keyboard scan code, or its pad
    // button ("RB") for a hint that has a keyboard key but no event.
    inline const Hint* MatchHint(std::span<const Hint> hints, std::string_view event, std::uint32_t keyboard, std::string_view pad = {}) {
        for (const auto& hint : hints) {
            if (!hint.enabled) continue;
            if ((!hint.event.empty() && hint.event == event) || (hint.keyboard && hint.keyboard == keyboard) ||
                (hint.event.empty() && !pad.empty() && hint.gamepad == pad))
                return &hint;
        }
        return nullptr;
    }

    inline constexpr std::pair<std::string_view, std::uint32_t> kPadButtons[]{
        {"A", FUSIONUI_PAD_A},   {"B", FUSIONUI_PAD_B},   {"X", FUSIONUI_PAD_X},       {"Y", FUSIONUI_PAD_Y},
        {"LB", FUSIONUI_PAD_LB}, {"RB", FUSIONUI_PAD_RB}, {"LT", FUSIONUI_PAD_LT},     {"RT", FUSIONUI_PAD_RT},
        {"Back", FUSIONUI_PAD_BACK}, {"Start", FUSIONUI_PAD_START}, {"LS", FUSIONUI_PAD_LS}, {"RS", FUSIONUI_PAD_RS}};

    inline std::uint32_t PadButton(std::string_view name) {
        const auto found = std::ranges::find(kPadButtons, name, &std::pair<std::string_view, std::uint32_t>::first);
        return found != std::end(kPadButtons) ? found->second : camp::kNoPad;
    }

    // A hint's gamepad name for a FUSIONUI_PAD_*; nullptr for none or a button the workshop menu does not route (D-pad).
    inline const char* PadHintName(std::uint32_t pad) {
        const auto found = std::ranges::find(kPadButtons, pad, &std::pair<std::string_view, std::uint32_t>::second);
        return found != std::end(kPadButtons) ? found->first.data() : nullptr;
    }

    // FO4's settlement bar: PEOPLE, FOOD, WATER, POWER, DEFENSE, BEDS, HAPPINESS (trend toward its target), SIZE (the
    // budget). Food, water and beds short of the people who need them, and defense under food + water, show as warnings as
    // in vanilla.
    inline std::vector<camp::SettlementStat> SettlementStats(const MenuData& data) {
        if (!data.settlement) return {};
        const auto& s = *data.settlement;
        const float needs = s.people - s.robots;
        const auto whole = [](float value) { return std::to_string(std::lround(std::max(value, 0.0F))); };
        const int trend = std::lround(s.happinessTarget) > std::lround(s.happiness) ? 1 : std::lround(s.happinessTarget) < std::lround(s.happiness) ? -1 : 0;
        // FO4's bar with its icons (FusionUI's settlement.* keys); the size is the BUDGET bar above, so no SIZE entry.
        return {{fusionhud::i18n::Text("$PEOPLE", "PEOPLE"), whole(s.people), 0, false, "settlement.people"},
                {fusionhud::i18n::Text("$FOOD", "FOOD"), whole(s.food), 0, s.food < needs, "settlement.food"},
                {fusionhud::i18n::Text("$WATER", "WATER"), whole(s.water), 0, s.water < needs, "settlement.water"},
                {fusionhud::i18n::Text("$POWER", "POWER"), whole(s.power), 0, false, "settlement.power"},
                {fusionhud::i18n::Text("$SAFETY", "DEFENSE"), whole(s.defense), 0, s.defense < s.food + s.water, "settlement.defense"},
                {fusionhud::i18n::Text("$BEDS", "BEDS"), whole(s.beds), 0, s.beds < needs, "settlement.beds"},
                {fusionhud::i18n::Text("$HAPPINESS", "HAPPINESS"), whole(s.happiness), trend, false, "settlement.happiness"}};
    }

    struct Assignment {
        std::optional<std::string> supplyLine;  // where it goes, which may be unknown
        std::vector<std::string> work, beds;    // the names of the objects the settler owns
        bool sleeps{};                          // robots need no bed
    };
    inline camp::CardRow UnassignedRow() { return {.label = fusionhud::i18n::Text("$FusionHUD_SettlerUnassigned", "Unassigned"), .missing = true}; }
    // An object a settler works: who has it, empty while nobody does.
    inline std::vector<camp::CardRow> WorkerRows(std::string worker) {
        return {worker.empty() ? UnassignedRow() : camp::CardRow{.label = std::move(worker)}};
    }
    inline std::vector<camp::CardRow> AssignmentRows(const Assignment& settler, std::string supplyLine) {
        std::vector<camp::CardRow> rows;
        // Its own row: a settlement's name beside the label overlaps it on the narrow FO76 card.
        if (settler.supplyLine) rows.push_back({.label = std::move(supplyLine)});
        if (settler.supplyLine && !settler.supplyLine->empty()) rows.push_back({.label = *settler.supplyLine});
        std::vector<std::pair<std::string_view, int>> counted;
        for (const auto& name : settler.work) {
            const auto found = std::ranges::find(counted, std::string_view(name), &std::pair<std::string_view, int>::first);
            if (found != counted.end()) ++found->second;
            else counted.emplace_back(name, 1);
        }
        for (const auto& [name, count] : counted) rows.push_back({.label = std::string(name), .value = count > 1 ? std::to_string(count) : std::string{}});
        if (rows.empty()) rows.push_back(UnassignedRow());
        for (const auto& name : settler.beds) rows.push_back({.label = name});
        if (settler.beds.empty() && settler.sleeps) rows.push_back({.label = fusionhud::i18n::Text("$FusionHUD_SettlerNoBed", "No Bed"), .missing = true});
        return rows;
    }

    // Whether the card's frame has anything in it; the FO4 style draws the name above an empty frame otherwise.
    inline bool CardHasContent(const camp::Card& card) {
        return !card.banner.empty() || !card.built.empty() || card.stored > 0 || !card.description.empty() ||
               std::ranges::any_of(card.sections, [](const camp::CardSection& section) { return !section.rows.empty(); });
    }

    // The tiles a style can show from the first listed one, with some to scroll into. A build mod's tab holds thousands,
    // and the overlay copies the model every frame, so the rest go without name and picture.
    inline std::pair<std::size_t, std::size_t> NearTiles(const MenuData& data, const UiState& ui) {
        constexpr std::size_t kBefore = 16, kAfter = 64;
        const auto first = static_cast<std::size_t>(std::max(0, ui.nav.firstItem));
        return {first - std::min(first, kBefore), std::min(data.items.size(), first + kAfter)};
    }

    inline camp::Model BuildModel(const MenuData& data, const UiState& ui) {
        camp::Model model;
        model.modify = data.modify;
        model.buildLabel = data.Label("$BUILD", "BUILD");
        model.modifyLabel = data.Label("$MODIFY", "MODIFY");
        const auto& modeKey = data.ModeOnTagKey() ? data.keys.tag : data.keys.mode;
        model.modeKey = modeKey + ")";
        model.modePad = PadButton(modeKey);
        model.gamepad = data.gamepad;
        model.keepExpanded = data.modify;
        for (const auto& category : data.categories) {
            camp::Category shown{.icon = category.icon, .label = category.label, .enabled = category.enabled};
            for (const auto& sub : category.subs) shown.subs.push_back(sub.label);
            model.categories.push_back(std::move(shown));
        }
        const auto focused = static_cast<std::size_t>(ui.nav.item), variant = static_cast<std::size_t>(ui.nav.variant);
        model.items.resize(data.items.size());
        for (auto [i, last] = NearTiles(data, ui); i < last; ++i) {
            const auto& tile = data.items[i];
            const auto& shown = i == focused && variant < tile.variants.size() ? tile.variants[variant] : tile;
            model.items[i] = {.name = tile.label, .thumbnail = shown.thumbnail, .state = shown.state, .hasVariants = tile.variants.size() > 1};
        }
        if (focused < data.items.size() && data.items[focused].variants.size() > 1) {
            const auto& tile = data.items[focused];
            for (const auto& member : tile.variants) model.variants.push_back({.name = member.label, .thumbnail = member.thumbnail, .state = member.state});
            model.variantGroup = tile.group;
        }
        model.variantsMinimized = ui.variantsMinimized;
        model.nav = ui.nav;
        model.budget = data.budget;
        model.budgetStored = data.budgetStored;
        model.blueprintBudget = data.blueprintBudget;
        model.budgetLabel = fusionhud::i18n::Text("$FusionHUD_BudgetCaps", "BUDGET");
        model.storedLabel = fusionhud::i18n::Text("$FusionHUD_StoredBracket", "STORED]");
        model.blueprintBudgetLabel = fusionhud::i18n::Text("$FusionHUD_BlueprintBudget", "BLUEPRINT BUDGET");
        model.variantCount = fusionhud::i18n::Text("$FusionHUD_VariantCount", "Variants: {1}/{2}");
        model.variantNone = data.modify ? std::string{} : fusionhud::i18n::Text("$FusionHUD_VariantNone", "Variants: None");
        model.none = data.Label("$None", "None");
        model.message = ui.panel == Panel::Clean && !data.cleanQuestion.empty() ? data.cleanQuestion : data.message;
        model.stats = SettlementStats(data);
        model.card = data.card;
        model.card.builtLabel = fusionhud::i18n::Text("$FusionHUD_BuiltColon", "BUILT:");
        model.card.storedLabel = fusionhud::i18n::Text("$FusionHUD_StoredColon", "STORED:");
        model.card.moreLabel = fusionhud::i18n::Text("$FusionHUD_More", "More");
        model.cardExpanded = ui.cardExpanded;
        model.cardScroll = ui.cardScroll;
        if (ui.panel != Panel::None)
            for (const auto& option : PanelOptions(data, ui, ui.panel)) model.quickMenu.options.push_back({option.label, option.enabled});
        model.quickMenu.selected = ui.panelRow;
        model.quickMenu.question = ui.panel == Panel::StoreScrap || ui.panel == Panel::Clean;
        if (!data.list.empty()) {
            model.blueprints.title = data.listTitle;
            model.blueprints.rows = data.list;
            model.blueprints.selected = ui.listRow;
        }

        const auto& k = data.keys;
        const auto hint = [&](const std::string& key, std::string label, bool enabled = true) {
            model.hints.push_back({key + ")", std::move(label), enabled, data.gamepad ? PadButton(key) : camp::kNoPad});
        };
        hint(modeKey, data.modify ? data.Label("$BUILD", "Build") : data.Label("$MODIFY", "Modify"));
        const auto* tile = detail::Focused(data, ui);
        const auto stockOnly = [&](Slot slot) {
            const auto* button = StockOnlyButton(data.stock, slot);
            if (button) hint(data.gamepad ? std::string(PadName(slot)) : button->key, data.Label(button->label, button->label.substr(1)), button->enabled);
            return button != nullptr;
        };
        const auto stockBar = [&](auto&& ours, auto&& before) {
            bool exit{};
            for (const auto& button : data.stock) {
                if (button.slot == Slot::Exit && !std::exchange(exit, true)) before();
                if (ours(button.slot)) continue;
                const auto english = button.label.starts_with('$') ? button.label.substr(1) : button.label;
                hint(data.gamepad ? std::string(PadName(button.slot)) : button.key, data.Label(button.label, english), button.enabled);
            }
            if (!exit) before();
        };
        // Build's B / TAB: Cancel while it puts a ghost away or backs out of a strip, else Exit. A pad shows no other
        // Exit, View being the build camera's.
        const bool commanding = Commanding(data.stock);
        const bool backs = commanding || ui.nav.focus != camp::Focus::Categories || (ui.nav.sub >= 0 && !data.passInput);
        const auto cancel = [&] {
            if (backs || data.gamepad) hint(k.cancel, backs ? data.Label("$CANCEL", "Cancel") : data.Label("$EXIT", "Exit"));
            if (!data.gamepad) hint(k.exit, data.Label("$EXIT", "Exit"));
        };
        if (!data.hostHints) {
        } else if (data.passInput && !data.Editing()) {
            if (!data.modify) {
                for (const auto slot : {Slot::A, Slot::X, Slot::RB}) stockOnly(slot);
                cancel();
            }
        } else if (!data.list.empty()) {
            hint(k.accept, data.Label("$SELECT", "Select"));
            hint(k.navigate, fusionhud::i18n::Text("$FusionHUD_Navigate", "Navigate"));
            hint(k.cancel, data.Label("$CANCEL", "Cancel"));
        } else if (data.Editing()) {
            // Modify's actions grey out without a target instead of disappearing. The stock buttons only FO4
            // has take their slot with the game's label and key.
            if (!stockOnly(Slot::A))
                hint(k.accept, data.canRepair ? data.Label("$REPAIR", "Repair") : data.wire ? data.Label("$ATTACH WIRE", "Attach Wire")
                             : data.holding ? data.Label("$PLACE", "Place") : data.Label("$MOVE", "Move"),
                     data.target);
            if (!stockOnly(Slot::X) && !(data.holding && data.cyclesPlacement)) hint(k.x, data.CanStore() ? fusionhud::i18n::Text("$FusionHUD_StoreScrap", "Store/Scrap") : data.Label("$SCRAP", "Scrap"), (data.target && !data.wire) || data.CanScrapScenery());
            if (!stockOnly(Slot::Y) && data.canWire) hint(k.y, data.Label("$ATTACH WIRE", "Attach Wire"));
            stockOnly(Slot::RB);
            hint(k.cancel, commanding || data.holding || data.target ? data.Label("$CANCEL", "Cancel") : data.Label("$EXIT", "Exit"),
                 commanding || data.holding || !data.target);
            if (!data.passInput) hint(k.categories, data.Label("$CATEGORIES", "Categories"), !data.holding);
            if (!data.gamepad) {
                hint("T", data.Label("$TAG FOR SEARCH", "Tag for Search"), data.target && !data.wire);
                hint(k.options, data.Label("$OPTIONS", "Options"));
            }
        } else if (data.modify) {
            if (!data.items.empty()) {
                const bool list = ui.nav.focus != camp::Focus::Categories;
                const auto label = list && tile && !tile->action.empty() ? tile->action : data.Label("$SELECT", "Select");
                hint(k.accept, label, !list || (tile && tile->state == camp::TileState::Buildable));
                hint(k.navigate, fusionhud::i18n::Text("$FusionHUD_Navigate", "Navigate"));
            }
            hint(k.categories, data.Label("$CATEGORIES", "Categories"));
            hint(k.exit, data.Label("$EXIT", "Exit"));
        } else {
            const bool provider = tile && !tile->key.id.empty() && tile->key.entry == kNoEntry;
            const auto build = [&] {
                hint(k.accept, provider ? (tile->action.empty() ? data.Label("$SELECT", "Select") : tile->action) : data.Label("$BUILD", "Build"),
                     tile && (provider ? tile->state == camp::TileState::Buildable : data.canBuild));
            };
            const auto tag = [&] {
                if (data.selected.entry != kNoEntry) hint(data.ModeOnTagKey() ? k.mode : k.tag, data.Label("$TAG FOR SEARCH", "Tag for Search"));
            };
            const auto own = [&] {
                hint(k.navigate, fusionhud::i18n::Text("$FusionHUD_Navigate", "Navigate"));
                hint(k.categories, data.Label("$CATEGORIES", "Categories"));
                if (!data.gamepad || std::ranges::find(data.stock, Slot::Y, &StockButton::slot) == data.stock.end())
                    hint(k.options, data.Label("$OPTIONS", "Options"));
                cancel();
            };
            if (data.stock.empty()) {
                build();
                hint(k.navigate, fusionhud::i18n::Text("$FusionHUD_Navigate", "Navigate"));
                hint(k.categories, data.Label("$CATEGORIES", "Categories"));
                tag();
                hint(k.options, data.Label("$OPTIONS", "Options"));
                cancel();
            } else {
                // The settler's actions lead, as in Modify.
                for (const auto slot : {Slot::A, Slot::X, Slot::RB}) stockOnly(slot);
                stockBar(
                    [&](Slot slot) {
                        if (slot != Slot::Y && StockOnlyButton(data.stock, slot)) return true;
                        if (slot == Slot::A) build();
                        if (slot == Slot::RB) tag();
                        return slot == Slot::A || slot == Slot::RB || slot == Slot::B || slot == Slot::Exit;
                    },
                    own);
            }
        }
        for (const auto& provided : data.hints) {
            const auto key = provided.key.empty() ? "?" : provided.key;
            model.hints.push_back({key + ")", provided.label, provided.enabled,
                                   data.gamepad && !provided.gamepad.empty() ? PadButton(provided.gamepad) : camp::kNoPad});
        }
        model.cameraDot = data.cameraDot;
        if (data.passInput)
            for (const auto& line : data.help)
                if (!line.empty()) model.cameraHelp.push_back(line);
        return model;
    }

    // The budget and the settlement's ratings, and the Build / Modify `title` where it shares their row. The key hints still name
    // the mode key.
    inline void HideTopRow(camp::Model& model, bool title) {
        model.stats.clear();
        model.budgetLabel.clear();
        model.budgetStored = 0;
        model.blueprintBudget = -1;
        if (!title) return;
        model.buildLabel.clear();
        model.modifyLabel.clear();
    }

    // Where the overlay drew the item card, in stage units (published from the render thread).
    struct CardGeometry {
        float left{}, right{}, bottom{};
        float hintTop = 1027;
        std::optional<std::array<float, 4>> preview;
        float listShift{}, cardShift{};  // the side panels' offsets on a wide screen
    };

    // Where the 3D preview of the selection goes, as fractions of the screen (left, top, right, bottom): under the card,
    // on fusionui's 1920 x 1080 stage fitted and centred. Nothing when it isn't shown or doesn't fit.
    inline std::optional<std::array<float, 4>> PreviewArea(const MenuData& data, const UiState& ui, float width, float height, const CardGeometry& card) {
        if (data.modify || data.target || data.passInput || ui.nav.focus == camp::Focus::Categories || data.card.name.empty() || ui.cardExpanded ||
            width <= 0 || height <= 0 || card.right <= card.left)
            return std::nullopt;
        constexpr float kStageWidth = 1920, kStageHeight = 1080;
        const float scale = std::min(width / kStageWidth, height / kStageHeight);
        const float x = (width - kStageWidth * scale) / 2, y = (height - kStageHeight * scale) / 2;
        const auto area = card.preview.value_or(std::array{card.left, card.bottom + 20, card.right, card.hintTop - 20});
        if (area[3] - area[1] < 80 || area[2] <= area[0]) return std::nullopt;
        return std::array{(x + area[0] * scale) / width, (y + area[1] * scale) / height, (x + area[2] * scale) / width, (y + area[3] * scale) / height};
    }
}
