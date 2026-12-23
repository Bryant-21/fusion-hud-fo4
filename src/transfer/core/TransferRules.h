#pragma once
#include "fusionui/Abi.h"
#include "fusionui/screens/Inventory.h"
#include "core/InventoryRows.h"
#include "core/ItemSorterRules.h"
#include "core/ListRules.h"
#include "hud/UiText.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <format>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fusionhud::transfer {
    namespace screens = fusionui::screens;
    using Translate = std::function<std::string(std::string_view)>;

    // Menus that open over the transfer screen (pause or the alt-tab pause, console, message box, examine, loading screen).
    // While one is open the window neither draws nor takes input; vanilla ContainerMenu sits under them the same way.
    struct MenusAbove {
        bool examine{}, messageBox{}, pause{}, console{}, loading{};
    };
    constexpr bool MenuAboveOpen(const MenusAbove& above) {
        return above.examine || above.messageBox || above.pause || above.console || above.loading;
    }

    // [Transfer] bLargePreview: the model large behind the stats card, where `slot` fits it into the gap above it. A gun or
    // melee weapon is long and flat and spans the gap between the lists; anything else, grenades and mines too, fills its
    // whole circle, so it stays between the tabs and the card.
    inline screens::PreviewSlot LargePreview(screens::PreviewSlot slot, float aspect, bool longWeapon) {
        const float beside = 2 * std::min(slot.x, 1 - slot.x) * aspect;
        slot.size = std::max(slot.size, std::min(longWeapon ? 0.45F : 0.32F, beside));
        slot.y = 0.37F;
        return slot;
    }

    using namespace lists;
    using lists::Matches;  // beside the tab filter Matches(entry, tab, barter) below

    // FO4 container filters file Holo and Notes under Misc, so tabs for them are left out. `engineTab` is the
    // filter sortItems sorts.
    enum class TabKind { Filter, New, Favorites, Armor, Apparel, FoodWater, AidOnly };
    struct Tab {
        std::string_view key;    // translation key; key + "Mine" is the player panel's header
        std::string_view label;  // used when the key has no translation
        std::uint32_t flag;
        std::uint32_t engineTab;
        TabKind kind = TabKind::Filter;
    };
    enum TabIndex : std::size_t { kNewTab, kInventoryTab, kFavoritesTab, kWeaponsTab, kArmorTab, kApparelTab, kFoodWaterTab,
                                  kAidTab, kMiscTab, kJunkTab, kModsTab, kAmmoTab };
    inline constexpr std::array<Tab, 12> kTabs{{{"$InventoryCategoryNew", "New", 0xFFFFFFFFu, 0, TabKind::New},
                                                {"$INVENTORY", "Inventory", 0xFFFFFFFFu, 0},
                                                {"$InventoryCategoryFavorites", "Favorites", 0xFFFFFFFFu, 0, TabKind::Favorites},
                                                {"$InventoryCategoryWeapons", "Weapons", 1u << 1, 1},
                                                {"$InventoryCategoryArmor", "Armor", 1u << 2, 2, TabKind::Armor},
                                                {"$InventoryCategoryApparel", "Apparel", 1u << 2, 2, TabKind::Apparel},
                                                {"$InventoryCategoryFoodWater", "Food/Water", 1u << 3, 3, TabKind::FoodWater},
                                                {"$InventoryCategoryAid", "Aid", 1u << 3, 3, TabKind::AidOnly},
                                                {"$InventoryCategoryMisc", "Misc", 1u << 9, 4},
                                                {"$InventoryCategoryJunk", "Junk", 1u << 10, 5},
                                                {"$InventoryCategoryMods", "Mods", 1u << 11, 6},
                                                {"$InventoryCategoryAmmo", "Ammo", 1u << 12, 7}}};

    // ContainerMenuMode as the engine passes it to SetContainerInfo.
    enum class Mode { Loot, Steal, Pickpocket, Teammate, PowerArmor, JunkJet, Workbench };

    // Loot, Teammate and Workbench take the player's stacks; stealing and power armor do not.
    constexpr bool BulkMode(Mode mode) { return mode == Mode::Loot || mode == Mode::Teammate || mode == Mode::Workbench; }

    // One entry of the movie's playerListArray / containerListArray, which the engine fills and splices in step with
    // its own list, so `index` is also the C++ list index transferItem and show3D take.
    struct Entry {
        std::uint32_t index{};
        std::string name;  // the label without provider markup (pull::LabelOf)
        int stars{};
        bool unique{};
        int count{1};
        int barterCount{};  // barter: the part of the stack already moved into the offer
        bool offered{};     // barter: the part of an offer shown on the side it would go to
        bool equipped{};
        bool favorite{};
        bool tagged{};
        bool legendary{};
        bool quest{};
        bool locked{};
        bool suppressQuantity{};
        bool isNew{};
        bool armor{};        // iconclass::ArmorPiece; other apparel is Apparel
        bool foodWater{};
        bool levelLocked{};  // a provider's item level above the player's
        std::optional<float> freshness;  // a provider's meter on the row, 0..1 (food spoilage)
        std::optional<std::uint32_t> filterFlag;
        int value{-1};  // getItemValue: barter price, or base value
        std::vector<screens::hud::IconRun> iconRuns;
        std::string iconRender;                       // a render still pending: its runs replace iconRuns once drawn
        std::string iconKey;                          // a fixed fusionui icon; wins over iconRuns
        Stats stats;
        bool key{};                                   // a KEYM: grouped under the keyring row
        int iconKind{-1};                             // iconclass::Glyph for icontint::Color; below 0 keeps the row colour
        bool unusedAmmo{};                            // ammo no weapon the player carries fires (TRANSFER UNUSED)
        bool spareAid{};                              // aid other than stimpaks (TRANSFER AID)
        int group{itemsorter::kNoGroup};              // [ItemSorter] category (lists::ByCategory)
        std::string favoriteKey;
        std::uint32_t radBadge{};
    };

    inline int DisplayCount(const Entry& entry) { return entry.count - entry.barterCount; }

    // ListFilterer.EntryMatchesFilter, and BarterListFilterer's "nothing left to offer" rule.
    inline bool Matches(const Entry& entry, std::size_t tab, bool barter) {
        const auto& t = kTabs[tab < kTabs.size() ? tab : kInventoryTab];
        if (entry.filterFlag && (*entry.filterFlag & t.flag) == 0) return false;
        if (barter && DisplayCount(entry) == 0) return false;
        switch (t.kind) {
            case TabKind::New: return entry.isNew;
            case TabKind::Favorites: return entry.favorite;
            case TabKind::Armor: return entry.armor;
            case TabKind::Apparel: return !entry.armor;
            case TabKind::FoodWater: return entry.foodWater;
            case TabKind::AidOnly: return !entry.foodWater;
            case TabKind::Filter: break;
        }
        return true;
    }

    inline std::vector<std::size_t> Visible(std::span<const Entry> entries, std::size_t tab, bool barter) {
        std::vector<std::size_t> shown;
        for (std::size_t i = 0; i < entries.size(); ++i)
            if (Matches(entries[i], tab, barter)) shown.push_back(i);
        return shown;
    }

    inline constexpr std::size_t kKeyringRow = static_cast<std::size_t>(-1);

    // Only the player's own panel (side 0) folds keys; a corpse or container shows each key as a row to take.
    inline bool FoldsKeys(std::size_t side) { return side == 0; }

    struct Arrangement {
        Order order;
        std::string_view query;
        bool keyring{};
        bool keyringOpen{};
    };

    inline std::vector<std::size_t> Arrange(std::span<const Entry> entries, std::size_t tab, bool barter, const Arrangement& how) {
        std::vector<std::size_t> rows;
        for (const auto at : Visible(entries, tab, barter))
            if (how.query.empty() || Matches(entries[at].name, how.query)) rows.push_back(at);
        const auto [sort, descending] = how.order;
        if (sort == Sort::Name) {
            std::vector<std::string> keys(entries.size());
            for (const auto at : rows) keys[at] = NameKey(entries[at].name);
            std::ranges::stable_sort(rows, [&](std::size_t a, std::size_t b) { return descending ? keys[a] > keys[b] : keys[a] < keys[b]; });
        } else if (sort != Sort::Game) {
            std::ranges::stable_sort(rows, [&](std::size_t a, std::size_t b) {
                return Before(Key(entries[a].stats, sort), Key(entries[b].stats, sort), descending);
            });
        }
        if (ByCategory(how.order)) std::ranges::stable_sort(rows, {}, [&](std::size_t at) { return entries[at].group; });
        std::ranges::stable_sort(rows, {}, [&](std::size_t at) { return !entries[at].offered; });
        if (!how.keyring) return rows;
        std::vector<std::size_t> keys;
        for (std::size_t i = 0; i < rows.size(); ++i)
            if (entries[rows[i]].key) keys.push_back(i);
        std::vector<std::size_t> arranged;
        for (const auto& row : ProjectKeyring(rows.size(), keys, how.keyringOpen)) arranged.push_back(row.header ? kKeyringRow : rows[row.index]);
        return arranged;
    }

    // Complete: accept the one-item offer a per-item barter just made (and drop it again if the engine refused).
    enum class Command { Transfer, Complete, AcceptTrade, ResetTrade, TakeAll, YButton, ToggleEquip, Lock, Sort, Tab, Focus, Quantity, Inspect, Exit, Bulk, Invest, ModButton, Repair };
    // A selection move or a quantity change only updates the pickpocket odds; rebuilding both lists for each made
    // scrolling a large inventory stutter.
    inline bool ChangesRows(Command command) { return command != Command::Focus && command != Command::Quantity; }

    struct RowOptions {
        bool tools{}, icons{}, favoriteKeys{}, radBadge{};
        bool operator==(const RowOptions&) const = default;
    };
    // Without the ContainerMenuBase::UpdateList_Helper hook (`listRewritten`) the rows are polled instead.
    struct RowsDue {
        bool dirty{}, resized{}, optionsChanged{}, listRewritten{}, hooked{}, intervalPassed{};
    };
    inline bool RowsNeeded(const RowsDue& due) {
        return due.dirty || due.resized || due.optionsChanged || ((due.listRewritten || !due.hooked) && due.intervalPassed);
    }

    struct PanelKey {
        std::uint64_t rows{};
        std::size_t tab{};
        bool barter{};
        Order order;
        std::string query;
        bool keyring{}, keyringOpen{};
        std::size_t page{};
        bool plainCurrency{};
        Columns columns{};
        std::size_t pageSize{};
        bool cells{}, iconColors{};
        bool operator==(const PanelKey&) const = default;
    };

    inline screens::Item RowItem(const Entry& entry) {
        screens::Item item;
        item.name = entry.offered ? std::format("[{}] {}", fusionhud::i18n::Text("$FusionHUD_TradeOffer", "Offer"), entry.name) : entry.name;
        item.count = DisplayCount(entry);
        item.equipped = entry.equipped;
        item.favorite = entry.favorite;
        item.tagged = entry.tagged;
        item.quest = entry.quest;
        item.locked = entry.locked;
        item.disabled = entry.levelLocked;
        item.unique = entry.unique;
        if (entry.freshness) item.rowMeter = std::clamp(*entry.freshness, 0.0F, 1.0F);
        // The vanilla row only knows "legendary"; a provider's stars carry the count.
        item.legendaryStars = entry.stars > 0 ? entry.stars : entry.legendary ? 1 : 0;
        if (entry.value >= 0) item.value = entry.value;
        item.iconRuns = entry.iconRuns;
        item.iconKey = entry.iconKey;
        item.favoriteKey = entry.favoriteKey;
        item.radBadge = entry.radBadge;
        return item;
    }

    inline std::string OwnLabel(std::string_view key) {
        if (key == "$InventoryCategoryNew") return fusionhud::i18n::Text("$FusionHUD_New", "New");
        if (key == "$InventoryCategoryNewMine") return fusionhud::i18n::Text("$FusionHUD_MyNew", "My New");
        if (key == "$InventoryCategoryFavorites") return fusionhud::i18n::Text("$Favorites", "Favorites");
        if (key == "$InventoryCategoryFavoritesMine") return fusionhud::i18n::Text("$My Favorites", "My Favorites");
        if (key == "$InventoryCategoryArmor") return fusionhud::i18n::Text("$FusionHUD_Armor", "Armor");
        if (key == "$InventoryCategoryArmorMine") return fusionhud::i18n::Text("$FusionHUD_MyArmor", "My Armor");
        if (key == "$InventoryCategoryFoodWater") return fusionhud::i18n::Text("$FusionHUD_FoodWater", "Food/Water");
        if (key == "$InventoryCategoryFoodWaterMine") return fusionhud::i18n::Text("$FusionHUD_MyFoodWater", "My Food/Water");
        if (key == "$LOCK") return fusionhud::i18n::Text("$FusionHUD_Lock", "Lock");
        if (key == "$UNLOCK") return fusionhud::i18n::Text("$FusionHUD_Unlock", "Unlock");
        if (key == "$SETQUANTITY") return fusionhud::i18n::Text("$FusionHUD_SetQuantity", "Set Quantity");
        if (key == "$CONFIRMPURCHASE") return fusionhud::i18n::Text("$FusionHUD_ConfirmPurchase", "Confirm Purchase");
        if (key == "$CONFIRMSALE") return fusionhud::i18n::Text("$FusionHUD_ConfirmSale", "Confirm Sale");
        if (key == "$SecureTrade_NotEnoughCaps") return fusionhud::i18n::Text("$FusionHUD_NotEnoughCaps", "Not enough caps");
        if (key == "$TAKEBACK") return fusionhud::i18n::Text("$FusionHUD_TakeBack", "Take Back");
        if (key == "$RESET") return fusionhud::i18n::Text("$FusionHUD_Reset", "Reset");
        if (key == "$YOUPAY") return fusionhud::i18n::Text("$FusionHUD_YouPay", "You pay");
        if (key == "$VENDORPAYS") return fusionhud::i18n::Text("$FusionHUD_VendorPays", "Vendor pays");
        if (key == "$EVENTRADE") return fusionhud::i18n::Text("$FusionHUD_EvenTrade", "Even trade");
        if (key == "$ConfirmTrade") return fusionhud::i18n::Text("$FusionHUD_ConfirmTrade", "Accept this trade?");
        if (key == "$CancelTradeInProgress") return fusionhud::i18n::Text("$FusionHUD_CancelTrade", "Cancel the trade in progress?");
        if (key == "$VENDOR") return fusionhud::i18n::Text("$FusionHUD_Vendor", "Vendor");
        if (key == "$VendorCapsShort") return fusionhud::i18n::Text("$FusionHUD_VendorCapsShort", "The vendor has only {1} caps");
        if (key == "$TRANSFERUNUSED") return fusionhud::i18n::Text("$FusionHUD_TransferUnused", "Transfer Unused");
        if (key == "$TRANSFERAID") return fusionhud::i18n::Text("$FusionHUD_TransferAid", "Transfer Non-Quick Heal Aid");
        if (key == "$Container_ConfirmTakeAll") return fusionhud::i18n::Text("$FusionHUD_ConfirmTakeAll", "Take all items?");
        if (key == "$STOREALL") return fusionhud::i18n::Text("$FusionHUD_StoreAll", "Store All");
        if (key == "$ConfirmStoreAll") return fusionhud::i18n::Text("$FusionHUD_ConfirmStoreAll", "Store all shown items?");
        return {};
    }

    // Panel headers as ContainerMenu.UpdateHeaderText builds them: "<filter>Mine" on the player's side, the
    // container's name on the other under the first filter and the filter's name otherwise.
    inline std::string PlayerTitle(std::size_t tab, const Translate& translate) {
        const auto& t = kTabs[std::min(tab, kTabs.size() - 1)];
        const auto key = std::string(t.key) + "Mine";
        auto text = translate(key);
        if (!text.empty() && text != key) return text;
        auto own = OwnLabel(key);
        return own.empty() ? "My " + std::string(t.label) : own;
    }
    inline std::string TabLabel(std::size_t tab, const Translate& translate) {
        const auto& t = kTabs[std::min(tab, kTabs.size() - 1)];
        auto text = translate(t.key);
        if (!text.empty() && text != t.key) return text;
        auto own = OwnLabel(t.key);
        return own.empty() ? std::string(t.label) : own;
    }
    inline std::string OtherTitle(std::size_t tab, std::string_view containerName, const Translate& translate) {
        return tab == kInventoryTab && !containerName.empty() ? std::string(containerName) : TabLabel(tab, translate);
    }

    inline std::string FormatNumber(double value) {
        if (!(value == value)) return "0";
        auto text = std::format("{:.1f}", value);
        if (text.ends_with(".0")) text.resize(text.size() - 2);
        return text == "-0" ? "0" : text;
    }
    inline std::string WeightText(double carried, double capacity) {
        return capacity > 0.0 ? FormatNumber(carried) + " / " + FormatNumber(capacity) : FormatNumber(carried);
    }

    inline std::array<bool, kTabs.size()> TabsWithItems(std::span<const Entry> player, std::span<const Entry> other, bool barter) {
        std::array<bool, kTabs.size()> enabled{};
        for (std::size_t tab = 0; tab < kTabs.size(); ++tab)
            enabled[tab] = tab == kInventoryTab || !Visible(player, tab, barter).empty() || !Visible(other, tab, barter).empty();
        return enabled;
    }

    // Take All asks first when a container shows more than 11 items.
    inline bool ConfirmsTakeAll(std::size_t shown) { return shown > 11; }

    // QuantityMenu.INV_MAX_NUM_BEFORE_QUANTITY_MENU.
    inline constexpr int kMaxBeforeQuantity = 5;

    // What a press on a row does. Containers (ContainerMenu.onItemPress): transfer `count` straight away or open the
    // quantity modal. Barter trades per item: a single item goes straight to the confirm
    // modal, a stack through the quantity modal first. `offers` ([Transfer] sTrade = barter) moves it into or out of the
    // pending offer instead, with the container's counts.
    struct Press {
        int count{};
        bool quantity{};
        bool confirm{};
    };
    // Shift held moves the whole stack and Ctrl one item, never through the quantity modal; a barter still asks the price.
    // A row FO4 flags suppressQuantityMenu keeps the game's own count.
    enum class Amount { Ask, Stack, One };
    inline Amount HeldAmount(bool shift, bool ctrl) { return shift ? Amount::Stack : ctrl ? Amount::One : Amount::Ask; }
    inline Press OnPress(const Entry& entry, bool barter, bool fromPlayer = false, bool offers = false, Amount amount = Amount::Ask) {
        const int available = DisplayCount(entry);
        if (available <= 0 || (fromPlayer && entry.locked)) return {};
        if (!barter && entry.suppressQuantity) return {entry.count, false, false};
        const bool confirm = barter && !offers;
        if (amount != Amount::Ask) return {amount == Amount::One ? 1 : available, false, confirm};
        if (confirm) return available == 1 ? Press{1, false, true} : Press{0, true, true};
        if (available <= kMaxBeforeQuantity) return {1, false, false};
        return {0, true, false};
    }

    using Quantity = fusionui::core::inventory::Quantity;

    // Digits typed into the quantity box. The first digit after the box opens, or after the slider moved the value, starts
    // a new number; Backspace drops the last digit. The value stays within 1..maximum.
    struct TypedQuantity {
        long long digits{-1};  // the number typed so far, capped at the maximum; -1 before the first digit
        // `digit` is 0-9, or -1 for Backspace.
        void Key(Quantity& quantity, int digit) {
            const bool typing = digits >= 0 && quantity.value == std::clamp<long long>(digits, 1, quantity.maximum);
            const long long base = typing ? digits : digit < 0 ? quantity.value : 0;
            digits = digit < 0 ? base / 10 : std::min<long long>(base * 10 + digit, quantity.maximum);
            quantity.value = static_cast<int>(std::clamp<long long>(digits, 1, quantity.maximum));
        }
    };

    // FO4 barter caps the payment at the vendor caps, so a sale worth more warns that the vendor pays only what it has.
    struct Deal {
        std::int64_t total{};
        bool buying{};
        bool affordable{true};
        bool vendorShort{};
    };
    inline Deal MakeDeal(int unitPrice, int count, bool buying, std::int64_t playerCaps, std::int64_t vendorCaps) {
        Deal deal{static_cast<std::int64_t>(std::max(unitPrice, 0)) * std::max(count, 0), buying};
        if (buying) deal.affordable = deal.total <= playerCaps;
        else deal.vendorShort = deal.total > vendorCaps;
        return deal;
    }

    struct Offer {
        bool pending{};
        std::int64_t owed{};  // what the player pays; below 0 the vendor pays
        bool affordable{true};
        bool vendorShort{};
        bool Acceptable() const { return pending && affordable; }
    };
    inline Offer MakeOffer(bool pending, std::int64_t owed, std::int64_t playerCaps, std::int64_t vendorCaps) {
        return {pending, owed, owed <= playerCaps, -owed > vendorCaps};
    }
    inline std::string_view BalanceKey(const Offer& offer) { return offer.owed > 0 ? "$YOUPAY" : offer.owed < 0 ? "$VENDORPAYS" : "$EVENTRADE"; }

    // The barter's MAX: the stack, cut to what the payer's caps buy (the player's when buying, the vendor's when
    // selling); at least one.
    inline int MaxQuantity(int unitPrice, int count, bool buying, std::int64_t playerCaps, std::int64_t vendorCaps) {
        const std::int64_t stack = std::max(count, 1);
        const std::int64_t afford = unitPrice > 0 ? (buying ? playerCaps : vendorCaps) / unitPrice : stack;
        return static_cast<int>(std::clamp<std::int64_t>(afford, 1, stack));
    }

    // FO4's ItemSorter fields (ContainerMenuBase::ItemSorter::SORT_ON_FIELD) as the cycling sort labels.
    inline std::string_view SortKey(int field) {
        constexpr std::array<std::string_view, 7> keys{"$SORT", "$SORT_DMG", "$SORT_ROF", "$SORT_RNG", "$SORT_ACC", "$SORT_VAL", "$SORT_WT"};
        return field >= 0 && field < static_cast<int>(keys.size()) ? keys[static_cast<std::size_t>(field)] : keys[0];
    }

    enum class Action { None, Transfer, TakeAll, EquipOrStore, Lock, Sort, Inspect, Exit, TransferUnused, TransferAid, ToPlayer, ToContainer, Invest, AcceptTrade, ResetTrade, ModButton, Repair, StoreAll };

    struct HintSpec {
        std::uint32_t pad;
        std::string_view key;    // keyboard key shown in the bar
        std::string_view label;  // translation key
        bool enabled;
        Action action;
    };

    // Words the windows show, as {translation key, English used when the game has no translation}.
    inline constexpr std::array<std::pair<std::string_view, std::string_view>, 48> kTexts{{
        {"$TransferPlayerLabel", "Player"}, {"$INVEST", "Invest"},
        {"$STORE", "Store"}, {"$TAKE", "Take"}, {"$STEAL", "Steal"}, {"$PLACE", "Place"}, {"$LOAD", "Load"},
        {"$UNLOAD", "Unload"}, {"$TAKE ALL", "Take All"}, {"$UNLOAD ALL", "Unload All"}, {"$EQUIP", "Equip"},
        {"$UNEQUIP", "Unequip"}, {"$StoreAllJunk", "Store All Junk"}, {"$INSPECT", "Inspect"}, {"$EXIT", "Exit"},
        {"$BUY", "Buy"}, {"$SELL", "Sell"}, {"$ACCEPT", "Accept"}, {"$CANCEL", "Cancel"}, {"$OK", "OK"},
        {"$LOCK", "Lock"}, {"$UNLOCK", "Unlock"}, {"$SORT", "Sort"}, {"$SORT_DMG", "Sort (DMG)"},
        {"$SORT_ROF", "Sort (ROF)"}, {"$SORT_RNG", "Sort (RNG)"}, {"$SORT_ACC", "Sort (ACC)"}, {"$SORT_VAL", "Sort (VAL)"},
        {"$SORT_WT", "Sort (WT)"}, {"$SETQUANTITY", "Set Quantity"}, {"$CONFIRMPURCHASE", "Confirm Purchase"},
        {"$CONFIRMSALE", "Confirm Sale"}, {"$SecureTrade_NotEnoughCaps", "Not enough caps"}, {"$VENDOR", "Vendor"},
        {"$CONTAINER", "Container"}, {"$VendorCapsShort", "The vendor has only {1} caps"},
        {"$TRANSFERUNUSED", "Transfer Unused"}, {"$TRANSFERAID", "Transfer Non-Quick Heal Aid"},
        {"$Container_ConfirmTakeAll", "Take all items?"}, {"$TAKEBACK", "Take Back"}, {"$RESET", "Reset"},
        {"$YOUPAY", "You pay"}, {"$VENDORPAYS", "Vendor pays"}, {"$EVENTRADE", "Even trade"},
        {"$ConfirmTrade", "Accept this trade?"}, {"$CancelTradeInProgress", "Cancel the trade in progress?"},
        {"$STOREALL", "Store All"}, {"$ConfirmStoreAll", "Store all shown items?"}}};

    inline std::string HintLabel(std::string_view key, const Translate& translate) {
        auto text = translate(key);
        if (!text.empty() && text != key) return text;
        if (auto own = OwnLabel(key); !own.empty()) return own;
        for (const auto& [from, english] : kTexts)
            if (from == key) return std::string(english);
        return std::string(key.starts_with('$') ? key.substr(1) : key);
    }

    struct ContainerState {
        Mode mode{Mode::Loot};
        bool containerFocused{};
        bool listEmpty{};
        bool equippable{};
        bool equipped{};
        bool playerHasJunk{};
        bool locked{};
        bool lockable{};
        int sortField{};
        std::size_t tab{kInventoryTab};
        bool canTransferUnused{};
        bool canTransferAid{};
        bool canStoreAll{};
        bool gamepad{};
        bool otherListEmpty{};
        bool containerEmpty{};  // whatever the tab or the search shows
        std::string_view containerName;
        std::string_view acceptKey = "E";  // the player's keyboard Activate key
    };

    // The stock LT / RT to the other panel, on a pad only: ContainerMenu shows the one that applies, BarterMenu shows
    // both and greys the other.
    inline void SideHints(std::vector<HintSpec>& hints, bool barter, bool containerFocused, bool otherListEmpty, std::string_view containerName) {
        const bool toPlayer = containerFocused && !otherListEmpty, toContainer = !containerFocused && !otherListEmpty;
        if (barter || toPlayer) hints.push_back({FUSIONUI_PAD_LT, "LT", "$TransferPlayerLabel", toPlayer, Action::ToPlayer});
        if (barter || toContainer) hints.push_back({FUSIONUI_PAD_RT, "RT", containerName, toContainer, Action::ToContainer});
    }

    // ContainerMenu.PopulateButtonBar's order with its keys: [LT / RT], Transfer, Take All, [Equip / Store All Junk],
    // Inspect, Exit, Sort (cycling label). Fusion HUD's Store All follows Take All; Transfer Unused / Aid and Lock go
    // before Exit.
    inline std::vector<HintSpec> ContainerHints(const ContainerState& s) {
        const bool junkJet = s.mode == Mode::JunkJet;
        const bool stealing = s.mode == Mode::Pickpocket || s.mode == Mode::Steal;
        std::string_view transfer = junkJet ? (s.containerFocused ? "$UNLOAD" : "$LOAD")
                                    : s.containerFocused ? (stealing ? "$STEAL" : "$TAKE")
                                                         : (s.mode == Mode::Pickpocket ? "$PLACE" : "$STORE");
        const bool lockedRow = !s.containerFocused && s.locked;
        std::vector<HintSpec> hints;
        if (s.gamepad) SideHints(hints, false, s.containerFocused, s.otherListEmpty, s.containerName);
        hints.push_back({FUSIONUI_PAD_A, s.acceptKey, transfer, !s.listEmpty && !lockedRow, Action::Transfer});
        hints.push_back({FUSIONUI_PAD_X, "R", junkJet ? "$UNLOAD ALL" : "$TAKE ALL", s.containerFocused ? !s.listEmpty : !s.containerEmpty, Action::TakeAll});
        if (BulkMode(s.mode)) hints.push_back({FUSIONUI_PAD_START, "Q", "$STOREALL", s.canStoreAll, Action::StoreAll});
        if (s.mode == Mode::Teammate && s.containerFocused && s.equippable)
            hints.push_back({FUSIONUI_PAD_Y, "T", s.equipped ? "$UNEQUIP" : "$EQUIP", true, Action::EquipOrStore});
        else if (s.mode == Mode::Workbench)
            hints.push_back({FUSIONUI_PAD_Y, "T", "$StoreAllJunk", s.playerHasJunk, Action::EquipOrStore});
        hints.push_back({FUSIONUI_PAD_RS, "X", "$INSPECT", !s.listEmpty, Action::Inspect});
        // TRANSFER UNUSED / TRANSFER AID go on Y: the player's Ammo and Aid tabs offer them when the stock Y is not shown.
        const bool yFree = std::ranges::none_of(hints, [](const HintSpec& h) { return h.pad == FUSIONUI_PAD_Y; });
        if (yFree && !s.containerFocused && s.tab == kAmmoTab)
            hints.push_back({FUSIONUI_PAD_Y, "T", "$TRANSFERUNUSED", s.canTransferUnused, Action::TransferUnused});
        else if (yFree && !s.containerFocused && (s.tab == kAidTab || s.tab == kFoodWaterTab))
            hints.push_back({FUSIONUI_PAD_Y, "T", "$TRANSFERAID", s.canTransferAid, Action::TransferAid});
        // Lock is L / Y; Y stays with Equip / Store All Junk when the menu shows one.
        const bool yTaken = std::ranges::any_of(hints, [](const HintSpec& h) { return h.pad == FUSIONUI_PAD_Y; });
        if (s.lockable && !s.containerFocused && !s.listEmpty)
            hints.push_back({static_cast<std::uint32_t>(yTaken ? FUSIONUI_PAD_BACK : FUSIONUI_PAD_Y), "L", s.locked ? "$UNLOCK" : "$LOCK", true, Action::Lock});
        hints.push_back({FUSIONUI_PAD_B, "TAB", "$EXIT", true, Action::Exit});
        hints.push_back({FUSIONUI_PAD_LS, "Z", SortKey(s.sortField), true, Action::Sort});
        return hints;
    }

    struct BarterState {
        bool containerFocused{};
        bool listEmpty{};
        bool locked{};
        bool lockable{};
        int sortField{};
        bool gamepad{};
        bool otherListEmpty{};
        std::string_view containerName;
        bool canInvest{};  // BarterMenu.canInvest (Cap Collector)
        bool offers{};     // [Transfer] sTrade = barter
        Offer offer;
        bool offeredRow{};
        std::string_view acceptKey = "E";
    };

    // BarterMenu.PopulateButtonBar's order with its keys: [LT / RT], Sell / Buy, Sort, Exit, Inspect, Invest (greyed
    // without the perk; on View, not the stock RB, which turns tabs with LB). Accept and Reset show with `offers` only; Reset
    // takes the pad's Y from Lock while an offer is pending. Fusion HUD's Lock goes before Exit.
    inline std::vector<HintSpec> BarterHints(const BarterState& s) {
        const bool lockedRow = !s.containerFocused && s.locked;
        std::vector<HintSpec> hints;
        if (s.gamepad) SideHints(hints, true, s.containerFocused, s.otherListEmpty, s.containerName);
        hints.push_back({FUSIONUI_PAD_A, s.acceptKey, s.offeredRow ? "$TAKEBACK" : s.containerFocused ? "$BUY" : "$SELL", !s.listEmpty && !lockedRow, Action::Transfer});
        if (s.offers) hints.push_back({FUSIONUI_PAD_X, "R", "$ACCEPT", s.offer.Acceptable(), Action::AcceptTrade});
        const bool reset = s.offers && s.offer.pending;
        if (reset) hints.push_back({FUSIONUI_PAD_Y, "T", "$RESET", true, Action::ResetTrade});
        hints.push_back({FUSIONUI_PAD_LS, "Z", SortKey(s.sortField), true, Action::Sort});
        if (s.lockable && !s.containerFocused && !s.listEmpty && !reset)
            hints.push_back({FUSIONUI_PAD_Y, "L", s.locked ? "$UNLOCK" : "$LOCK", true, Action::Lock});
        hints.push_back({FUSIONUI_PAD_B, "TAB", "$EXIT", true, Action::Exit});
        hints.push_back({FUSIONUI_PAD_RS, "X", "$INSPECT", !s.listEmpty, Action::Inspect});
        hints.push_back({FUSIONUI_PAD_BACK, "Q", "$INVEST", s.canInvest, Action::Invest});
        return hints;
    }

    // Runs of white space and line breaks become one space.
    inline std::string OneLine(std::string_view text) {
        std::string line;
        for (const char c : text) {
            if (!std::isspace(static_cast<unsigned char>(c))) line += c;
            else if (!line.empty() && line.back() != ' ') line += ' ';
        }
        if (line.ends_with(' ')) line.pop_back();
        return line;
    }

    inline std::optional<double> Number(std::string_view text) {
        while (!text.empty() && text.front() == ' ') text.remove_prefix(1);
        double value{};
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        if (error != std::errc{} || end == text.data()) return std::nullopt;
        return value;
    }

    // A bulk move never takes what is worn, favourited, a quest item or locked. Store All takes the rows the tab and the
    // search show, less keys, which the keyring keeps.
    struct BulkFilter {
        Action preset{};
        std::size_t tab{kInventoryTab};
        std::string_view query;
    };
    inline bool Bulks(const Entry& e, const BulkFilter& filter) {
        if (DisplayCount(e) <= 0 || e.quest || e.equipped || e.favorite || e.locked) return false;
        switch (filter.preset) {
            case Action::TransferUnused: return e.unusedAmmo;
            case Action::TransferAid: return e.spareAid;
            case Action::StoreAll: return !e.key && Matches(e, filter.tab, false) && (filter.query.empty() || Matches(e.name, filter.query));
            default: return false;
        }
    }
    inline std::vector<std::size_t> BulkRows(std::span<const Entry> player, const BulkFilter& filter) {
        std::vector<std::size_t> rows;
        for (std::size_t i = 0; i < player.size(); ++i)
            if (Bulks(player[i], filter)) rows.push_back(i);
        return rows;
    }

    // A bulk run moves one row per step. The engine refused the last one when it is still there with its count and no
    // other row has gone; the run skips it and goes on.
    struct BulkRun {
        std::size_t skip{};  // refused rows at the front of `rows`
        std::size_t rows{};  // rows there were at the last step
        std::string last;    // the row the last step moved, as name:count
    };
    inline std::optional<std::size_t> NextBulk(std::span<const Entry> player, std::span<const std::size_t> rows, BulkRun& run) {
        const auto id = [&](std::size_t n) { return std::format("{}:{}", player[rows[n]].name, player[rows[n]].count); };
        if (run.skip < rows.size() && rows.size() == run.rows && id(run.skip) == run.last) ++run.skip;
        if (run.skip >= rows.size()) return std::nullopt;
        run.rows = rows.size();
        run.last = id(run.skip);
        return rows[run.skip];
    }
}
