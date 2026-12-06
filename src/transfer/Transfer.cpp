#include "pch.h"
#include "transfer/Transfer.h"
#include "transfer/Preview.h"
#include "transfer/core/PreviewRules.h"
#include "transfer/core/TransferRules.h"
#include "fnvui/FnvUi.h"
#include "GameIDs.h"
#include "core/ItemMark.h"
#include "core/HoverCardRules.h"
#include "fusionframework/Hooks.h"
#include "fusionframework/Translations.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "fusionui/fo4/MenuRefs.h"
#include "fusionui/fo4/Style.h"
#include "fusionui/screens/InventoryModals.h"
#include "hud/ButtonBar.h"
#include "hud/Client.h"
#include "hud/ItemTint.h"
#include "hud/ItemIcons.h"
#include "hud/Pull.h"
#include "hud/Settings.h"
#include "hud/UiText.h"
#include "inspect/Inspect.h"
#include "lists/ItemSorter.h"
#include "lists/Lists.h"
#include "lists/Parts.h"
#include "pipboy/Pipboy.h"

#include <imgui.h>

#include <chrono>
#include <cmath>
#include <format>
#include <map>
#include <mutex>
#include <type_traits>
#include <unordered_set>

namespace fusionhud::transfer {
    namespace {
        using Value = Scaleform::GFx::Value;
        using Clock = std::chrono::steady_clock;
        namespace fo4 = fusionui::fo4;
        namespace menurefs = fusionui::fo4::menurefs;

        // Where BGSCodeObj.show3D is kept while the window hides the vanilla 3D item preview.
        constexpr const char* kNativeShow3D = "FusionHUDNativeShow3D";
        // Set on the stock movie while the native window stands in for it; list decorators (Tales) skip it then.
        constexpr const char* kOpenFlag = "B21FusionTransfer";
        constexpr const char* kRenderer = "FusionHUDTransferPreview";
        constexpr auto kRowsInterval = std::chrono::milliseconds(150);
        constexpr auto kCardInterval = std::chrono::milliseconds(400);
        constexpr int kMaxBulkSteps = 512;

        // Complete: accept the one-item offer a per-item barter just made (and drop it again if the engine refused).
        enum class Command { Transfer, Complete, TakeAll, YButton, ToggleEquip, Lock, Sort, Tab, Focus, Quantity, Inspect, Exit, Bulk, Invest };
        struct Request {
            Command command;
            int side{};
            std::uint32_t index{};
            int count{};
            int tab{};
        };

        struct ListOptions {
            bool tools{true}, columns{true}, search{true}, icons{true}, remember{true}, descending{};
            Sort sort{Sort::Game};
        };

        // What the window draws; built on the main thread, copied by the render thread when the revision moves.
        struct Snapshot {
            std::uint64_t revision{};
            std::uint64_t session{};
            bool barter{};
            Mode mode{};
            std::array<std::vector<Entry>, 2> entries;  // 0 player, 1 container / vendor
            std::array<std::vector<screens::Item>, 2> rows;
            std::vector<std::string> tabs;
            std::vector<std::string> playerTitles, otherTitles;
            std::vector<std::pair<std::string, std::string>> labels;
            std::string playerWeight, otherWeight, playerCaps, otherCaps, pickpocket;
            std::int64_t playerCapsValue{}, otherCapsValue{};
            std::array<std::array<int, kTabs.size()>, 2> sorts{};
            bool playerHasJunk{}, equippable{}, equipped{}, lockable{}, bulkBusy{}, canInvest{};
            int cardSide{-1};
            std::uint32_t cardIndex{};
            screens::Item card;
            ListOptions lists;
            std::array<Order, 2> orders{};
        };

        struct Selection {
            int side{-1};
            std::uint32_t index{};
            bool operator==(const Selection&) const = default;
        };

        std::mutex g_mutex;
        Snapshot g_shared;
        std::vector<Request> g_requests;
        Selection g_selection;
        struct PreviewRequest {
            std::uint64_t session{};
            Selection selection;
            std::optional<screens::PreviewSlot> slot;
        } g_previewRequest;

        Preview g_preview;
        RE::BSTSmartPointer<RE::ExtraDataList> g_previewExtra;
        Clock::time_point g_previewIdle;
        std::array<Order, 2> g_remembered{};
        std::array<bool, 2> g_rememberedValid{};

        void ClearPreviewSlot() {
            std::lock_guard lock(g_mutex);
            g_previewRequest.slot.reset();
        }

        void ClosePreview() {
            g_preview.Close();
            g_previewExtra.reset();
        }

        // TRANSFER UNUSED / TRANSFER AID in progress: one row per row refresh until none is left.
        struct Bulk {
            Action preset{};
            int steps{};
            std::string last;  // the row the previous step moved; still there unchanged means the engine refused
            Clock::time_point next{};
        };

        // Main-thread state of the menu the window is attached to.
        struct MenuState {
            RE::ContainerMenuBase* menu{};
            std::uint64_t session{};
            bool leased{};
            double alpha{1.0};
            bool mouseChildren{true};
            Value code;
            bool failed{};
            bool dirty{true};
            Clock::time_point nextRows{}, nextCard{};
            std::array<std::uint32_t, 2> sizes{};
            Selection card{};
            Snapshot snapshot;
            std::optional<Bulk> bulk;
            Opener opener;
        } g_state;

        bool Enabled() {
            static bool value{true};
            static Clock::time_point next{};
            if (const auto now = Clock::now(); now >= next) {
                value = settings::Effective()->GetBool("Transfer", "bEnabled", true);
                next = now + std::chrono::seconds(1);
            }
            return value;
        }

        ListOptions Options() {
            const auto shared = fusionhud::lists::Settings();
            const bool tools = shared.enabled && shared.container;
            return {.tools = tools, .columns = tools, .search = tools && shared.search, .icons = tools && shared.icons,
                    .remember = shared.remember, .descending = shared.descending, .sort = shared.sort};
        }

        Order StartOrder(std::size_t side, const ListOptions& options) {
            std::lock_guard lock(g_mutex);
            return options.remember && g_rememberedValid[side] ? g_remembered[side] : Order{options.sort, options.descending};
        }

        void RememberOrder(std::size_t side, Order order) {
            std::lock_guard lock(g_mutex);
            g_remembered[side] = order;
            g_rememberedValid[side] = true;
        }

        std::string Translate(std::string_view key) { return fusionframework::translations::Translate(key); }

        double Number(const Value& object, const char* name, double fallback) {
            Value value;
            if (!object.IsObject() || !object.GetMember(name, &value)) return fallback;
            return value.IsNumber() ? value.GetNumber() : value.IsInt() ? value.GetInt() : value.IsUInt() ? value.GetUInt() : fallback;
        }
        bool Flag(const Value& object, const char* name) {
            Value value;
            return object.IsObject() && object.GetMember(name, &value) && value.IsBoolean() && value.GetBoolean();
        }
        std::string Text(const Value& object, const char* name) {
            Value value;
            return object.IsObject() && object.GetMember(name, &value) && value.IsString() ? value.GetString() : "";
        }

        const RE::BGSInventoryItem::Stack* StackAt(const RE::BGSInventoryItem& item, std::uint32_t index) {
            const auto* stack = item.stackData.get();
            for (; stack && index; --index) stack = stack->nextStack.get();
            return stack;
        }

        // The reference that holds a list entry: tentative barter rows show on the other side before ownership changes.
        RE::NiPointer<RE::TESObjectREFR> OwnerOf(const RE::InventoryUserUIInterfaceEntry& entry) {
            const auto* inventory = RE::BGSInventoryInterface::GetSingleton();
            if (!inventory) return {};
            for (const auto& agent : inventory->agentArray)
                if (agent.handleID == entry.invHandle.id) return agent.itemOwner.get();
            return {};
        }

        struct Stack {
            RE::BGSInventoryItem* item{};
            const RE::BGSInventoryItem::Stack* stack{};
            std::uint32_t stackIndex{};
            RE::NiPointer<RE::TESObjectREFR> owner;
            const RE::InventoryUserUIInterfaceEntry* entry{};
        };
        Stack StackOf(RE::ContainerMenuBase& menu, bool inContainer, std::uint32_t index) {
            Stack out;
            out.entry = menu.GetInventoryItemByListIndex(inContainer, index);
            const auto* inventory = RE::BGSInventoryInterface::GetSingleton();
            if (!out.entry || !inventory || out.entry->stackIndex.empty()) return {};
            out.item = const_cast<RE::BGSInventoryItem*>(inventory->RequestInventoryItem(out.entry->invHandle.id));
            if (!out.item || !out.item->object) return {};
            out.stackIndex = out.entry->stackIndex.front();
            out.stack = StackAt(*out.item, out.stackIndex);
            out.owner = OwnerOf(*out.entry);
            return out;
        }

        FUSIONHUD_ItemSubject SubjectOf(const Stack& stack, RE::ContainerMenuBase& menu, bool inContainer) {
            return {sizeof(FUSIONHUD_ItemSubject), stack.item ? stack.item->object : nullptr,
                    stack.stack ? stack.stack->extra.get() : nullptr, stack.owner.get(), menu.containerRef.get().get(),
                    stack.stackIndex, inContainer, FUSIONHUD_LIST_TRANSFER};
        }

        void PlaySound(Value& code, const char* sound) {
            Value name(sound);
            code.Invoke("PlaySound", nullptr, &name, 1);
        }

        // The engine's ContainerMenuBase::InspectItem reads the movie's own selection, which the hidden vanilla lists
        // don't track; this is the same body for the window's selection: suppress the menu and open Inspect on the
        // entry for its owner.
        void Inspect(RE::ContainerMenuBase& menu, bool inContainer, std::uint32_t index) {
            const auto stack = StackOf(menu, inContainer, index);
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!stack.item || !player) return;
            menu.SetMenuSuppressed(true);
            const RE::ObjectRefHandle owner = stack.owner.get() == player ? player->GetHandle() : menu.containerRef;
            using Show = void (*)(const RE::ObjectRefHandle&, const RE::InventoryInterface::Handle&, std::uint32_t, bool, bool, bool);
            static REL::Relocation<Show> show{ids::Inspect::ShowInspectMenu};
            show(owner, stack.entry->invHandle, stack.stackIndex, true, false, true);
        }

        void ToggleLock(RE::ContainerMenuBase& menu, std::uint32_t index) {
            if (const auto stack = StackOf(menu, false, index); stack.item && stack.owner)
                itemlocks::ToggleStack(*stack.owner, stack.item->object, stack.stackIndex);
        }

        void StepBulk(RE::ContainerMenuBase& menu, Value& code) {
            auto& bulk = *g_state.bulk;
            const auto now = Clock::now();
            if (now < bulk.next || g_state.dirty) return;
            const auto& player = g_state.snapshot.entries[0];
            const auto at = BulkMode(g_state.snapshot.mode) ? NextBulk(player, bulk.preset) : std::nullopt;
            const auto identity = at ? std::format("{}:{}", player[*at].name, player[*at].count) : std::string{};
            if (!at || ++bulk.steps > kMaxBulkSteps || identity == bulk.last || menu.playerInv.entriesInvalid ||
                !menu.partialPlayerUpdateList.empty()) {
                spdlog::info("transfer: bulk transfer done after {} rows", bulk.steps - 1);
                g_state.bulk.reset();
                g_state.dirty = true;
                return;
            }
            bulk.last = identity;
            bulk.next = now + 2 * kRowsInterval;
            Value args[]{Value(player[*at].index), Value(static_cast<std::uint32_t>(player[*at].count)), Value(false)};
            code.Invoke("transferItem", nullptr, args, 3);
            g_state.dirty = true;
        }

        void Run(RE::ContainerMenuBase& menu, bool barter, const Request& request) {
            Value code;
            if (!menu.menuObj.GetMember("BGSCodeObj", &code) || !code.IsObject()) return;
            const bool inContainer = request.side == 1;
            switch (request.command) {
                case Command::Transfer: {
                    Value args[]{Value(request.index), Value(static_cast<std::uint32_t>(request.count)), Value(inContainer)};
                    code.Invoke("transferItem", nullptr, args, 3);
                    break;
                }
                case Command::Complete: {
                    // The window has asked already, so this is what the OK of the engine's own "Complete trade?" box does.
                    // sendXButton only opens that box (OnButtonEventRelease), and a sendYButton on the still-pending offer
                    // its "Cancel trade in progress?" box.
                    if (!barter) break;
                    auto& barterMenu = static_cast<RE::BarterMenu&>(menu);
                    if (barterMenu.barteredItems.empty()) spdlog::warn("transfer: the vendor took no offer to complete");
                    else barterMenu.CompleteTrade();
                    break;
                }
                case Command::TakeAll: {
                    // Our modal has already asked; FO4's takeAllItems asks again ("Are you sure you want to take all?") past
                    // uConfirmContainerTakeAllMinimumItems, so that threshold is lifted for this one call.
                    auto* ini = RE::INISettingCollection::GetSingleton();
                    auto* minimum = ini ? ini->GetSetting("uConfirmContainerTakeAllMinimumItems:Interface") : nullptr;
                    const auto saved = minimum ? minimum->GetUInt() : 0;
                    if (minimum) minimum->SetUInt(UINT32_MAX);
                    code.Invoke("takeAllItems");
                    if (minimum) minimum->SetUInt(saved);
                    break;
                }
                case Command::YButton: code.Invoke("sendYButton"); break;
                case Command::Lock:
                    if (!inContainer) ToggleLock(menu, request.index);
                    break;
                case Command::ToggleEquip: {
                    Value args[]{Value(request.index), Value(inContainer)};
                    code.Invoke("toggleSelectedItemEquipped", nullptr, args, 2);
                    break;
                }
                case Command::Sort: {
                    Value args[]{Value(inContainer), Value(static_cast<std::uint32_t>(request.tab)), Value(true)};
                    code.Invoke("sortItems", nullptr, args, 3);
                    code.Invoke("updateSortButtonLabel", nullptr, args, 2);
                    break;
                }
                case Command::Tab:
                    // The tab bar filters both panels: re-sort each list for the tab, as changeItemFilter does for one.
                    if (request.count != 0) PlaySound(code, request.count > 0 ? "UIBarterHorizontalRight" : "UIBarterHorizontalLeft");
                    for (const bool side : {false, true}) {
                        Value args[]{Value(side), Value(static_cast<std::uint32_t>(request.tab)), Value(false)};
                        code.Invoke("sortItems", nullptr, args, 3);
                    }
                    break;
                case Command::Focus: {
                    Value args[]{Value(request.index), Value(inContainer), Value(-1)};
                    code.Invoke("updateItemPickpocketInfo", nullptr, args, 3);
                    if (request.count == 0) PlaySound(code, "UIMenuFocus");  // count 1: the selection moved with a tab change
                    break;
                }
                case Command::Quantity: {
                    Value args[]{Value(request.index), Value(inContainer), Value(request.count)};
                    code.Invoke("updateItemPickpocketInfo", nullptr, args, 3);
                    PlaySound(code, "UIMenuQuantity");
                    break;
                }
                case Command::Inspect: Inspect(menu, inContainer, request.index); break;
                case Command::Bulk:
                    if (!barter && !g_state.bulk) {
                        g_state.bulk = Bulk{static_cast<Action>(request.count)};
                        spdlog::info("transfer: bulk {}", request.count == static_cast<int>(Action::TransferUnused) ? "unused ammo" : "aid");
                    }
                    break;
                case Command::Exit: code.Invoke("exitMenu"); break;
                case Command::Invest:
                    if (barter) code.Invoke("confirmInvest");
                    break;
            }
        }

        // Stands in for BGSCodeObj.show3D while the window is up: the hidden movie's own selection changes unload the
        // vanilla model; the window draws its own preview.
        class Show3DHandler : public Scaleform::GFx::FunctionHandler {
            void Call(const Params& params) override {
                auto& code = g_state.code;
                if (!code.IsObject() || !code.HasMember(kNativeShow3D)) return;
                if (!g_state.leased) {
                    code.Invoke(kNativeShow3D, params.retVal, params.args, params.argCount);
                    return;
                }
                Value args[]{Value(-1), Value(false)};
                code.Invoke(kNativeShow3D, params.retVal, args, 2);
            }
        } g_show3D;

        void WrapShow3D(RE::ContainerMenuBase& menu) {
            Value code, existing;
            if (!menu.uiMovie || !menu.menuObj.GetMember("BGSCodeObj", &code) || !code.IsObject()) return;
            g_state.code = code;
            if (code.HasMember(kNativeShow3D) || !code.GetMember("show3D", &existing)) return;
            Value replacement;
            menu.uiMovie->CreateFunction(&replacement, &g_show3D);
            code.SetMember(kNativeShow3D, existing);
            code.SetMember("show3D", replacement);
            Value args[]{Value(-1), Value(false)};
            code.Invoke(kNativeShow3D, nullptr, args, 2);
        }

        fusionui::Client& Window();

        void Lease(RE::ContainerMenuBase& menu) {
            if (!std::exchange(g_state.leased, true)) {
                g_state.alpha = Number(menu.menuObj, "alpha", 1.0);
                Value children;
                g_state.mouseChildren = !menu.menuObj.GetMember("mouseChildren", &children) || !children.IsBoolean() || children.GetBoolean();
                spdlog::info("transfer: native window over {}", menu.menuName.c_str());
                // Vanilla's own preview (the green Pip-Boy effect, following the hidden movie's selection) stays off.
                menu.inv3DModelManager.DisableRendering(kRenderer);
            }
            // The vanilla movie stays loaded and keeps the engine's lists; only its panels are hidden.
            menu.menuObj.SetMember("alpha", Value(0.0));
            menu.menuObj.SetMember("mouseChildren", Value(false));
            // Its hidden lists still click UIMenuFocus on every selection move, which a tab's re-sort makes per row.
            menu.menuObj.SetMember("playFocusSounds", Value(false));
            menu.menuObj.SetMember(kOpenFlag, Value(true));
            buttonbar::OwnHints(menu.menuName.c_str(), true);
        }

        void Release(RE::ContainerMenuBase& menu) {
            ClosePreview();
            ClearPreviewSlot();
            fusionui::Close(Window());
            g_state.opener = {};
            g_state.bulk.reset();
            if (!std::exchange(g_state.leased, false)) return;
            menu.inv3DModelManager.EnableRendering(kRenderer);
            buttonbar::OwnHints(menu.menuName.c_str(), false);
            if (!menu.menuObj.IsObject()) return;
            menu.menuObj.SetMember("alpha", Value(g_state.alpha));
            menu.menuObj.SetMember("mouseChildren", Value(g_state.mouseChildren));
            menu.menuObj.SetMember("playFocusSounds", Value(true));
            menu.menuObj.SetMember(kOpenFlag, Value(false));
            Value code, native;
            if (menu.menuObj.GetMember("BGSCodeObj", &code) && code.IsObject() && code.GetMember(kNativeShow3D, &native)) {
                code.SetMember("show3D", native);
                code.SetMember(kNativeShow3D, Value());
            }
            // Lets the vanilla movie reload its own selection's card and 3D model.
            if (menu.menuObj.HasMember("InvalidateLists")) menu.menuObj.Invoke("InvalidateLists");
            spdlog::info("transfer: {} handed back to its movie", menu.menuName.c_str());
        }

        struct RowFacts {
            std::unordered_set<std::uint32_t> recent;  // the Pip-Boy NEW list
            std::unordered_set<const RE::TESForm*> usedAmmo;
            ListOptions lists;
        };

        // Ammo any weapon the player carries fires (its instance ammo when modded, else the base record's).
        std::unordered_set<const RE::TESForm*> CarriedAmmo() {
            std::unordered_set<const RE::TESForm*> used;
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || !player->inventoryList) return used;
            const RE::BSAutoReadLock lock{player->inventoryList->rwLock};
            for (const auto& item : player->inventoryList->data) {
                const auto* weapon = item.object ? item.object->As<RE::TESObjectWEAP>() : nullptr;
                if (!weapon) continue;
                if (weapon->weaponData.ammo) used.insert(weapon->weaponData.ammo);
                for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get()) {
                    const auto* extra = stack->extra.get();
                    const auto* data = extra ? extra->GetByType<RE::ExtraInstanceData>() : nullptr;
                    if (const auto* instance = data ? static_cast<const RE::TESObjectWEAP::InstanceData*>(data->data.get()) : nullptr;
                        instance && instance->ammo)
                        used.insert(instance->ammo);
                }
            }
            return used;
        }

        RowFacts ReadFacts(bool rows) {
            RowFacts facts;
            facts.lists = Options();
            std::array<std::uint32_t, 256> recent{};
            for (std::uint32_t i = 0, n = pipboy::NewItems(recent.data(), static_cast<std::uint32_t>(recent.size())); i < n; ++i)
                facts.recent.insert(recent[i]);
            if (rows) facts.usedAmmo = CarriedAmmo();
            return facts;
        }

        bool FoodOrDrink(const RE::TESBoundObject* object) {
            const auto* alch = object ? object->As<RE::AlchemyItem>() : nullptr;
            if (!alch) return false;
            if (alch->IsFood()) return true;
            constexpr std::array<std::string_view, 5> keywords{"ObjectTypeFood", "ObjectTypeDrink", "ObjectTypeWater",
                                                               "ObjectTypeNukaCola", "ObjectTypeAlcohol"};
            return std::ranges::any_of(keywords, [&](std::string_view keyword) { return alch->HasKeywordString(keyword); });
        }

        Entry ReadEntry(RE::ContainerMenuBase& menu, const Value& row, bool inContainer, std::uint32_t index, bool barter, const RowFacts& facts) {
            Entry entry;
            entry.index = index;
            const auto label = pull::LabelOf(Text(row, "text"));
            entry.name = label.text;
            entry.stars = label.stars;
            entry.unique = label.unique;
            entry.count = static_cast<int>(Number(row, "count", 1));
            entry.barterCount = static_cast<int>(Number(row, "barterCount", 0));
            entry.equipped = Number(row, "equipState", 0) != 0;
            entry.favorite = Number(row, "favorite", 0) > 0;
            entry.tagged = Flag(row, "taggedForSearch");
            entry.legendary = Flag(row, "isLegendary");
            entry.suppressQuantity = Flag(row, "suppressQuantityMenu");
            if (const auto flag = Number(row, "filterFlag", -1); flag >= 0) entry.filterFlag = static_cast<std::uint32_t>(flag);
            const auto& lists = facts.lists;
            if (const auto stack = StackOf(menu, inContainer, index); stack.item && stack.stack) {
                auto* object = stack.item->object;
                const auto extra = pull::ItemRowOf(SubjectOf(stack, menu, inContainer));
                entry.locked = itemlocks::Locked(object, stack.stack->extra.get());
                const auto mark = itemmark::Merge(entry.stars, entry.unique, extra.stars, extra.unique);
                entry.stars = mark.stars;
                entry.unique = mark.unique;
                if (object->Is(RE::ENUM_FORM_ID::kKEYM)) entry.name = fusionhud::lists::KeyName(entry.name, RE::TESFullName::GetFullName(*object));
                const auto sorted = itemsorter::Of(object, entry.name);
                entry.name = sorted.name;
                entry.group = sorted.group;
                entry.levelLocked = extra.levelLocked;
                entry.freshness = extra.freshness;
                entry.quest = stack.item->IsQuestObject(stack.stackIndex);
                entry.isNew = facts.recent.contains(object->formID);
                if (const auto* armor = object->As<RE::TESObjectARMO>()) entry.armor = armor->armorData.rating > 0;
                entry.foodWater = FoodOrDrink(object);
                entry.key = object->Is(RE::ENUM_FORM_ID::kKEYM);
                entry.unusedAmmo = object->Is(RE::ENUM_FORM_ID::kAMMO) && !facts.usedAmmo.contains(object);
                if (const auto* aid = object->As<RE::AlchemyItem>()) entry.spareAid = !aid->HasKeywordString("ObjectTypeStimpak");
                if (lists.icons) {
                    entry.iconKey = extra.icon;
                    if (const auto tag = itemsorter::IconKey(sorted); entry.iconKey.empty() && !tag.empty()) entry.iconRuns = itemicons::Find(tag).runs;
                    if (entry.iconKey.empty() && entry.iconRuns.empty() && object->Is(RE::ENUM_FORM_ID::kAMMO)) entry.iconKey = "item.type.ammo";
                    if (entry.iconKey.empty() && entry.iconRuns.empty() && object->Is(RE::ENUM_FORM_ID::kNOTE)) entry.iconKey = "item.type.holotape";
                    if (entry.iconKey.empty() && entry.iconRuns.empty() && !extra.art.empty())
                        if (const auto icon = pull::IconFor(extra.art); icon && !icon->pending) entry.iconRuns = icon->runs;
                    if (entry.iconKey.empty() && entry.iconRuns.empty()) entry.iconRuns = itemicons::StackRuns(*object, stack.stack->extra.get());
                    entry.iconKind = itemsorter::GlyphOf(object, sorted);
                    if (entry.iconKey.empty()) entry.iconKey = hovercard::GlyphIcon(entry.iconKind);
                }
                if (lists.tools) entry.stats = fusionhud::lists::StackStats(*stack.item, stack.stackIndex, extra.weight, menu.uiMovie.get());
            }
            // Vendor rows carry their price; BarterMenu's GetItemValue is the barter price of one item.
            if (barter) entry.value = static_cast<int>(menu.GetItemValue(index, inContainer));
            if (lists.tools) {
                if (barter) entry.stats.value = entry.value >= 0 ? entry.value : -1;
                SetCount(entry.stats, DisplayCount(entry));
            }
            return entry;
        }

        std::uint32_t Caps(RE::TESObjectREFR* ref) {
            auto* caps = RE::TESForm::GetFormByID(0x0000000F);
            std::uint32_t count{};
            if (ref && caps) ref->GetItemCount(count, caps, false);
            return count;
        }

        std::string Weight(RE::TESObjectREFR* ref) {
            if (!ref) return {};
            auto* actor = ref->As<RE::Actor>();
            const float capacity = actor ? actor->GetActorValue(*RE::ActorValue::GetSingleton()->carryWeight) : 0.0F;
            return WeightText(ref->GetWeightInContainer(), capacity);
        }

        void ReadPanels(RE::ContainerMenuBase& menu, bool barter, Snapshot& snapshot) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto container = menu.containerRef.get();
            snapshot.playerWeight = Weight(player);
            const auto playerCaps = Caps(player);
            snapshot.playerCaps = std::to_string(playerCaps);
            snapshot.playerCapsValue = playerCaps;
            snapshot.otherWeight = Weight(container.get());
            snapshot.otherCaps.clear();
            snapshot.mode = static_cast<Mode>(std::clamp(static_cast<int>(menu.menuMode.underlying()), 0, 6));
            snapshot.playerHasJunk = Flag(menu.menuObj, "PlayerHasJunk");
            snapshot.canInvest = barter && Flag(menu.menuObj, "canInvest");
            snapshot.lockable = itemlocks::Installed();
            snapshot.bulkBusy = g_state.bulk.has_value();
            for (std::size_t tab = 0; tab < kTabs.size(); ++tab) {
                const auto engine = kTabs[tab].engineTab;
                snapshot.sorts[0][tab] = static_cast<int>(menu.playerItemSorter.currentSort[engine].underlying());
                snapshot.sorts[1][tab] = static_cast<int>(menu.containerItemSorter.currentSort[engine].underlying());
            }
            if (barter) {
                // The engine writes the vendor's caps into VendorCaps_tf (UpdateEncumbranceAndCaps); the chest's count
                // stands in for a movie without that field.
                Value inventory, field;
                const auto shown = menu.menuObj.GetMember("ContainerInventory_mc", &inventory) && inventory.GetMember("VendorCaps_tf", &field)
                                       ? transfer::Number(Text(field, "text"))
                                       : std::nullopt;
                snapshot.otherCapsValue = shown ? static_cast<std::int64_t>(*shown) : static_cast<std::int64_t>(Caps(container.get()));
                snapshot.otherCaps = std::to_string(snapshot.otherCapsValue);
            }
            snapshot.pickpocket.clear();
            Value info, percent, caption;
            if (snapshot.mode == Mode::Pickpocket && menu.menuObj.GetMember("PickpocketInfo_mc", &info) && info.IsObject() &&
                info.GetMember("Percent_tf", &percent) && Flag(percent, "visible") && info.GetMember("Caption_tf", &caption))
                snapshot.pickpocket = Text(percent, "text") + Text(caption, "text");
        }

        std::string ContainerName(RE::ContainerMenuBase& menu, bool barter) {
            if (barter)
                if (const auto vendor = static_cast<RE::BarterMenu&>(menu).vendorActor.get())
                    if (const char* name = vendor->GetDisplayFullName()) return name;
            const auto container = menu.containerRef.get();
            const char* name = container ? container->GetDisplayFullName() : nullptr;
            return name ? name : "";
        }

        void Build(RE::ContainerMenuBase& menu, bool barter) {
            auto& s = g_state;
            auto& snapshot = s.snapshot;
            const auto now = Clock::now();
            std::array<Value, 2> arrays;
            menu.menuObj.GetMember("playerListArray", &arrays[0]);
            menu.menuObj.GetMember("containerListArray", &arrays[1]);
            const std::array<std::uint32_t, 2> sizes{arrays[0].IsArray() ? arrays[0].GetArraySize() : 0u,
                                                     arrays[1].IsArray() ? arrays[1].GetArraySize() : 0u};
            Selection wanted;
            {
                std::lock_guard lock(g_mutex);
                wanted = g_selection;
            }
            const bool rows = s.dirty || now >= s.nextRows || sizes != s.sizes;
            const bool card = rows || wanted != s.card || now >= s.nextCard;
            if (!rows && !card) return;
            if (snapshot.session != s.session) {
                snapshot = {};
                snapshot.session = s.session;
                snapshot.barter = barter;
                const auto name = ContainerName(menu, barter);
                for (std::size_t tab = 0; tab < kTabs.size(); ++tab) {
                    snapshot.tabs.push_back(TabLabel(tab, Translate));
                    snapshot.playerTitles.push_back(PlayerTitle(tab, Translate));
                    snapshot.otherTitles.push_back(OtherTitle(tab, name, Translate));
                }
                for (const auto& [key, english] : kTexts) snapshot.labels.emplace_back(std::string(key), HintLabel(key, Translate));
                const auto options = Options();
                for (std::size_t side = 0; side < 2; ++side) snapshot.orders[side] = StartOrder(side, options);
            }
            const auto facts = ReadFacts(rows);
            if (rows) {
                snapshot.lists = facts.lists;
                for (std::uint32_t side = 0; side < 2; ++side) {
                    auto& entries = snapshot.entries[side];
                    auto& items = snapshot.rows[side];
                    entries.clear();
                    items.clear();
                    for (std::uint32_t i = 0; i < sizes[side]; ++i) {
                        Value row;
                        if (!arrays[side].GetElement(i, &row) || !row.IsObject()) continue;
                        entries.push_back(ReadEntry(menu, row, side == 1, i, barter, facts));
                        items.push_back(RowItem(entries.back()));
                    }
                }
                ReadPanels(menu, barter, snapshot);
                s.sizes = sizes;
                s.nextRows = now + kRowsInterval;
            }
            if (card) {
                s.card = wanted;
                s.nextCard = now + kCardInterval;
                snapshot.cardSide = -1;
                snapshot.equippable = snapshot.equipped = false;
                Value row;
                if (wanted.side >= 0 && wanted.index < sizes[wanted.side] && arrays[wanted.side].GetElement(wanted.index, &row) && row.IsObject()) {
                    const bool inContainer = wanted.side == 1;
                    if (const auto stack = StackOf(menu, inContainer, wanted.index); stack.item && stack.stack) {
                        auto entry = ReadEntry(menu, row, inContainer, wanted.index, barter, facts);
                        // One list row can merge several stacks; its displayed count is their sum.
                        int count{};
                        for (const auto index : stack.entry->stackIndex)
                            if (const auto* part = StackAt(*stack.item, index)) count += static_cast<int>(part->count);
                        Value info;
                        row.GetMember("ItemCardInfoList", &info);
                        const FUSIONHUD_InspectSubject subject{sizeof(FUSIONHUD_InspectSubject), nullptr, stack.item->object,
                                                              stack.stack->extra.get(), 0, stack.owner.get(), stack.stackIndex, 1};
                        auto item = inspect::StackCard(info, subject, Text(row, "text"), count);
                        const auto base = RowItem(entry);
                        item.name = base.name;
                        item.legendaryStars = std::max(item.legendaryStars, base.legendaryStars);
                        item.unique = base.unique;
                        item.equipped = base.equipped;
                        item.favorite = base.favorite;
                        item.locked = base.locked;
                        item.disabled = base.disabled;
                        item.rowMeter = base.rowMeter;
                        item.iconKey = base.iconKey;
                        item.iconRuns = base.iconRuns;
                        item.value = static_cast<int>(menu.GetItemValue(wanted.index, inContainer));
                        snapshot.card = std::move(item);
                        snapshot.cardSide = wanted.side;
                        snapshot.cardIndex = wanted.index;
                    }
                    if (inContainer && snapshot.mode == Mode::Teammate) {
                        Value args[]{Value(wanted.index), Value(true)}, result;
                        snapshot.equippable = s.code.Invoke("getSelectedItemEquippable", &result, args, 2) && result.IsBoolean() && result.GetBoolean();
                        snapshot.equipped = s.code.Invoke("getSelectedItemEquipped", &result, args, 2) && result.IsBoolean() && result.GetBoolean();
                    }
                }
            }
            s.dirty = false;
            std::lock_guard lock(g_mutex);
            snapshot.revision = g_shared.revision + 1;
            g_shared = snapshot;
        }

        ImGuiKey KeyboardKey(std::string_view key) {
            if (key.size() != 1 || key[0] < 'A' || key[0] > 'Z') return ImGuiKey_None;
            return static_cast<ImGuiKey>(ImGuiKey_A + (key[0] - 'A'));
        }

        ImGuiKey PadKey(std::uint32_t pad) {
            switch (pad) {
                case FUSIONUI_PAD_X: return ImGuiKey_GamepadFaceLeft;
                case FUSIONUI_PAD_Y: return ImGuiKey_GamepadFaceUp;
                case FUSIONUI_PAD_LS: return ImGuiKey_GamepadL3;
                case FUSIONUI_PAD_RS: return ImGuiKey_GamepadR3;
                case FUSIONUI_PAD_LT: return ImGuiKey_GamepadL2;
                case FUSIONUI_PAD_RT: return ImGuiKey_GamepadR2;
                case FUSIONUI_PAD_RB: return ImGuiKey_GamepadR1;
                case FUSIONUI_PAD_BACK: return ImGuiKey_GamepadBack;
                default: return ImGuiKey_None;  // A and B are the list's accept / cancel
            }
        }

        MenusAbove OpenMenusAbove() {
            return {.examine = menurefs::IsOpen<RE::ExamineMenu>(),
                    .messageBox = menurefs::IsOpen<RE::MessageBoxMenu>(),
                    .pause = menurefs::IsOpen<RE::PauseMenu>(),
                    .console = menurefs::IsOpen<RE::Console>(),
                    .loading = menurefs::IsOpen<RE::LoadingMenu>()};
        }

        class Window final : public Client {
        public:
            void OnDeviceLost() override { ClearPreviewSlot(); }
            void OnFocusChanged(bool focused) override {
                if (!focused) ClearPreviewSlot();
            }
            void OnContextCreated(const fusionui::FrameContext& frame) override {
                fo4::InitContext();
                fusionui::icons::Load(frame.d3d);
            }

            void Draw(const fusionui::FrameContext& frame) override {
                // Update only runs while ContainerMenu advances; a pause (alt-tab) opened over it must not wait for that.
                if (MenuAboveOpen(OpenMenusAbove())) {
                    ClearPreviewSlot();
                    fusionui::Close(*this);
                    return;
                }
                fusionui::icons::Load(frame.d3d);
                {
                    std::lock_guard lock(g_mutex);
                    if (g_shared.revision != view_.revision) view_ = g_shared;
                }
                if (view_.revision == 0 || view_.tabs.size() != kTabs.size()) {
                    ClearPreviewSlot();
                    return;
                }
                if (view_.session != session_) Reset();
                const bool barter = view_.barter;
                const auto& lists = view_.lists;
                const bool tools = lists.tools;
                std::array<std::vector<std::size_t>, 2> shown;
                std::array<std::vector<screens::Item>, 2> items;
                std::array<std::optional<double>, 2> shownWeight;
                for (std::size_t side = 0; side < 2; ++side) {
                    const auto& entries = view_.entries[side];
                    const Arrangement how{.order = tools ? order_[side] : Order{},
                                          .query = tools && lists.search ? std::string_view(query_[side]) : std::string_view{},
                                          .keyring = tools && FoldsKeys(side),
                                          .keyringOpen = keyringOpen_[side]};
                    shown[side] = Arrange(entries, static_cast<std::size_t>(tab_), barter, how);
                    std::vector<Stats> stats;
                    int keys{};
                    for (const auto at : shown[side]) {
                        if (at == kKeyringRow) continue;
                        stats.push_back(entries[at].stats);
                        if (entries[at].key) keys += DisplayCount(entries[at]);
                    }
                    pools_[side] = Pool(stats);
                    shownWeight[side] = TotalWeight(stats);
                    page_[side] %= ColumnPages(pools_[side]);
                    const auto columns = PageColumns(pools_[side], page_[side]);
                    for (const auto at : shown[side]) {
                        if (at == kKeyringRow) {
                            screens::Item keyring{.name = std::format("[{}] {}", keyringOpen_[side] ? "-" : "+", Label("$KEYRING")), .count = keys, .quest = true};
                            if (tools && lists.columns) keyring.cells.assign(columns.size(), "");
                            items[side].push_back(std::move(keyring));
                            continue;
                        }
                        auto item = view_.rows[side][at];
                        item.iconTint = itemtint::OfGlyph(entries[at].iconKind);
                        if (tools && lists.columns)
                            for (const auto column : columns)
                                item.cells.push_back(column == Sort::Ratio
                                                         ? fusionui::core::inventory::ValuePerWeight(static_cast<int>(entries[at].stats.value), entries[at].stats.weight)
                                                         : Cell(entries[at].stats, column));
                        items[side].push_back(std::move(item));
                    }
                    lists_[side].SetCount(static_cast<int>(items[side].size()));
                    if (keep_[side]) {
                        const auto found = std::ranges::find_if(shown[side], [&](std::size_t at) { return at != kKeyringRow && entries[at].index == *keep_[side]; });
                        if (found != shown[side].end()) lists_[side].Select(static_cast<int>(found - shown[side].begin()));
                        keep_[side].reset();
                    }
                }
                // A converted FNV mod that renames the currency (sInventoryCaps "Denarii") prices in it: no cap on the rows.
                const auto currency = barter ? fnvui::BarterText("sInventoryCaps") : std::nullopt;
                if (currency)
                    for (auto& side : items)
                        for (auto& item : side) item.currency.clear();
                // ContainerMenu.ValidateListHighlight: an emptied panel hands focus to the other one.
                if (items[column_].empty() && !items[1 - column_].empty()) column_ = 1 - column_;
                if (const auto at = Selected(column_, shown); at && view_.cardSide == column_ && view_.cardIndex == view_.entries[column_][*at].index) {
                    auto& row = items[column_][static_cast<std::size_t>(lists_[column_].Selected())];
                    const int count = row.count;
                    auto cells = std::move(row.cells);
                    const auto tint = row.iconTint;
                    row = view_.card;
                    row.count = count;
                    row.cells = std::move(cells);
                    row.iconTint = tint;
                }

                // Typing in a search field: its letters (W, S, E, Tab, Esc ...) are text, never list or hint keys.
                const bool typing = ImGui::GetIO().WantTextInput;
                const auto nav = typing ? fo4::Nav{} : fo4::ReadNav();
                const bool modal = modal_ != Modal::None;
                const auto at = Selected(column_, shown);
                const bool locked = column_ == 0 && at && view_.entries[0][*at].locked;
                const int sortField = view_.sorts[static_cast<std::size_t>(column_)][static_cast<std::size_t>(tab_)];
                const bool bulk = !view_.bulkBusy && BulkMode(view_.mode);
                const bool gamepad = frame.device == fusionui::Device::Gamepad;
                const std::string_view containerName = view_.otherTitles[kInventoryTab];
                std::vector<HintSpec> specs =
                    barter ? BarterHints({.containerFocused = column_ == 1, .listEmpty = items[column_].empty(), .locked = locked,
                                          .lockable = view_.lockable, .sortField = sortField, .gamepad = gamepad,
                                          .otherListEmpty = items[1 - column_].empty(), .containerName = containerName,
                                          .canInvest = view_.canInvest})
                           : ContainerHints({.mode = view_.mode,
                                             .containerFocused = column_ == 1,
                                             .listEmpty = items[column_].empty(),
                                             .equippable = view_.equippable,
                                             .equipped = view_.equipped,
                                             .playerHasJunk = view_.playerHasJunk,
                                             .locked = locked,
                                             .lockable = view_.lockable,
                                             .sortField = sortField,
                                             .tab = static_cast<std::size_t>(tab_),
                                             .canTransferUnused = bulk && NextBulk(view_.entries[0], Action::TransferUnused).has_value(),
                                             .canTransferAid = bulk && NextBulk(view_.entries[0], Action::TransferAid).has_value(),
                                             .gamepad = gamepad,
                                             .otherListEmpty = items[1 - column_].empty(),
                                             .containerName = containerName});
                std::vector<std::string> labels;
                labels.reserve(specs.size());
                for (const auto& spec : specs) labels.push_back(Label(spec.label));
                if (tools)
                    for (std::size_t i = 0; i < specs.size(); ++i)
                        if (specs[i].action == Action::Sort)
                            if (const auto sort = order_[column_].sort; sort != Sort::Game)
                                labels[i] = std::format("{} ({})", Label("$SORT"), lists::ColumnLabel(sort));
                std::vector<screens::Hint> hints;
                for (std::size_t i = 0; i < specs.size(); ++i) hints.push_back({specs[i].pad, specs[i].key.data(), labels[i].c_str(), specs[i].enabled});
                const auto enabled = TabsWithItems(view_.entries[0], view_.entries[1], barter);

                fo4::BeginMenu("##fusionhud-transfer", 0.0F, fo4::kFo76Stage);
                const auto corner = Label(barter ? "$VENDOR" : "$CONTAINER");
                const std::string currencyIcon = currency ? "" : "currency.caps";
                const auto amount = [&](const std::string& caps) { return currency && !caps.empty() ? std::format("{} {}", caps, *currency) : caps; };
                screens::TradeView tradeView{.kind = barter ? screens::TradeKind::Barter : screens::TradeKind::Container,
                                             .tabs = view_.tabs,
                                             .tabEnabled = enabled,
                                             .tab = tab_,
                                             // Off every stock hint: Z is the stock Sort. Barter's Invest is on View, so RB
                                             // is the next tab there too.
                                             .tabKeys = {ImGuiKey_C, ImGuiKey_V, FUSIONUI_PAD_LB, FUSIONUI_PAD_RB},
                                             .player = {view_.playerTitles[static_cast<std::size_t>(tab_)], view_.playerWeight, amount(view_.playerCaps), currencyIcon},
                                             .other = {view_.otherTitles[static_cast<std::size_t>(tab_)], view_.otherWeight, amount(view_.otherCaps), currencyIcon},
                                             .playerItems = items[0],
                                             .otherItems = items[1],
                                             .playerList = &lists_[0],
                                             .otherList = &lists_[1],
                                             .column = column_,
                                             .corner = corner,
                                             .hints = hints,
                                             .status = view_.pickpocket,
                                             .interactive = !modal,
                                             .session = view_.session};
                const bool searchKey = tools && lists.search && !modal && !typing && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_F);
                const std::string shownFormat = fusionhud::i18n::Text("$FusionHUD_ShownWeight", "SHOWN WT {}");
                const std::string columnsFormat = fusionhud::i18n::Text("$FusionHUD_ColumnsPage", "Columns {}/{} >");
                const std::string searchHint = fusionhud::i18n::Text("$FusionHUD_SearchHint", "Search...");
                for (std::size_t side = 0; side < 2 && tools; ++side) {
                    auto& panel = side == 0 ? tradeView.player : tradeView.other;
                    if (lists.columns) {
                        const auto columns = PageColumns(pools_[side], page_[side]);
                        for (std::size_t c = 0; c < columns.size(); ++c) {
                            panel.headings.emplace_back(lists::ColumnLabel(columns[c]));
                            if (columns[c] == order_[side].sort) panel.sortedHeading = static_cast<int>(c);
                        }
                        panel.descending = order_[side].descending;
                        if (const auto pages = ColumnPages(pools_[side]); pages > 1) {
                            const auto page = page_[side] + 1;
                            panel.pager = std::vformat(columnsFormat, std::make_format_args(page, pages));
                        }
                        if (shownWeight[side]) {
                            const auto weight = Cell({.weight = *shownWeight[side], .count = 1}, Sort::Weight);
                            panel.footnote = std::vformat(shownFormat, std::make_format_args(weight));
                        }
                    }
                    if (lists.search) {
                        panel.search = &query_[side];
                        panel.searchHint = searchHint;
                        panel.focusSearch = searchKey && column_ == static_cast<int>(side);
                    }
                }
                const std::array<std::string, 2> queries{query_[0], query_[1]};
                const auto result = screens::TradeMenu(tradeView, modal ? fo4::Nav{} : nav);
                for (std::size_t side = 0; side < 2; ++side) {
                    const auto& list = side == 0 ? result.player : result.other;
                    if (queries[side] != query_[side]) Keep(static_cast<int>(side), shown);
                    if (list.pager) page_[side] = (page_[side] + 1) % ColumnPages(pools_[side]);
                    if (list.heading >= 0) {
                        const auto columns = PageColumns(pools_[side], page_[side]);
                        if (static_cast<std::size_t>(list.heading) < columns.size())
                            SetOrder(static_cast<int>(side), Click(order_[side], columns[static_cast<std::size_t>(list.heading)]), pools_[side], shown);
                    }
                }
                if (modal) {
                    DrawModal(nav);
                } else {
                    column_ = result.column;
                    if (result.tab >= 0 && result.tab != tab_) {
                        // A clicked tab is silent; only the tab keys play the swipe (delta 0 marks a click).
                        const bool clicked = ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseReleased(ImGuiMouseButton_Left);
                        const int delta = clicked ? 0 : result.tab - tab_;
                        tab_ = result.tab;
                        quietFocus_ = Clock::now() + 2 * kRowsInterval + std::chrono::milliseconds(100);
                        Send({Command::Tab, 0, 0, delta, static_cast<int>(kTabs[static_cast<std::size_t>(tab_)].engineTab)});
                    }
                    const auto act = [&](Action action) { Act(action, shown); };
                    if (!result.inputConsumed) {
                        if (result.player.activated >= 0) {
                            column_ = 0;
                            act(Action::Transfer);
                        } else if (result.other.activated >= 0) {
                            column_ = 1;
                            act(Action::Transfer);
                        } else if (result.hint >= 0 && static_cast<std::size_t>(result.hint) < specs.size() && specs[result.hint].enabled)
                            act(specs[result.hint].action);
                        else if (nav.cancel)
                            act(Action::Exit);
                        else if (!typing) {
                            for (const auto& spec : specs) {
                                if (!spec.enabled) continue;
                                const auto key = KeyboardKey(spec.key), pad = PadKey(spec.pad);
                                if ((key != ImGuiKey_None && ImGui::IsKeyPressed(key, false)) || (pad != ImGuiKey_None && ImGui::IsKeyPressed(pad, false))) {
                                    act(spec.action);
                                    break;
                                }
                            }
                        }
                    }
                }
                fo4::EndMenu();
                Report(shown, !modal && frame.focused ? result.preview : std::nullopt);
            }

        private:
            void Reset() {
                session_ = view_.session;
                tab_ = static_cast<int>(kInventoryTab);
                modal_ = Modal::None;
                lists_ = {};
                // ContainerMenu opens on the container's list when it has anything.
                column_ = view_.entries[1].empty() ? 0 : 1;
                reported_ = {};
                order_ = view_.orders;
                query_ = {};
                keyringOpen_ = {};
                page_ = {};
                keep_ = {};
            }

            void Keep(int side, const std::array<std::vector<std::size_t>, 2>& shown) {
                if (const auto at = Selected(side, shown)) keep_[side] = view_.entries[side][*at].index;
            }

            void SetOrder(int side, Order order, std::span<const Sort> pool, const std::array<std::vector<std::size_t>, 2>& shown) {
                Keep(side, shown);
                order_[side] = order;
                page_[side] = PageOf(pool, order.sort, page_[side]);
                RememberOrder(static_cast<std::size_t>(side), order);
            }

            bool OnKeyring(int side, const std::array<std::vector<std::size_t>, 2>& shown) const {
                const int selected = lists_[side].Selected();
                return selected >= 0 && static_cast<std::size_t>(selected) < shown[side].size() && shown[side][static_cast<std::size_t>(selected)] == kKeyringRow;
            }

            std::string Label(std::string_view key) const {
                // A converted FNV mod's con_SetGameSetting texts (Nova Arizona's denarii vendors).
                if (view_.barter && (key == "$SecureTrade_NotEnoughCaps" || key == "$VendorCapsShort"))
                    if (auto text = fnvui::BarterText(key == "$VendorCapsShort" ? "sMerchantNoGold" : "sNotEnoughCaps")) return *text;
                for (const auto& [from, to] : view_.labels)
                    if (from == key) return to;
                if (key == "$KEYRING") return fusionhud::i18n::Text("$FusionHUD_Keyring", "Keyring");
                return std::string(key);
            }

            std::optional<std::size_t> Selected(int side, const std::array<std::vector<std::size_t>, 2>& shown) const {
                const int selected = lists_[side].Selected();
                if (selected < 0 || static_cast<std::size_t>(selected) >= shown[side].size()) return std::nullopt;
                const auto at = shown[side][static_cast<std::size_t>(selected)];
                return at == kKeyringRow ? std::nullopt : std::optional{at};
            }

            static void Send(const Request& request) {
                std::lock_guard lock(g_mutex);
                g_requests.push_back(request);
            }

            void Act(Action action, const std::array<std::vector<std::size_t>, 2>& shown) {
                const auto at = Selected(column_, shown);
                const Entry* entry = at ? &view_.entries[column_][*at] : nullptr;
                switch (action) {
                    case Action::Transfer: {
                        if (OnKeyring(column_, shown)) {
                            keyringOpen_[column_] = !keyringOpen_[column_];
                            return;
                        }
                        if (!entry) return;
                        const auto press = OnPress(*entry, view_.barter, column_ == 0);
                        if (!press.quantity && !press.confirm && press.count <= 0) return;
                        pending_ = {column_, entry->index, view_.rows[column_][*at].name, entry->value, press.confirm};
                        quantity_ = Quantity::Open(DisplayCount(*entry));
                        quantity_.value = press.quantity ? quantity_.value : std::max(press.count, 1);
                        confirmSelected_ = 0;
                        if (press.quantity) modal_ = Modal::Quantity;
                        else if (press.confirm) modal_ = Modal::Confirm;
                        else Send({Command::Transfer, column_, entry->index, press.count});
                        break;
                    }
                    case Action::TakeAll:
                        if (ConfirmsTakeAll(shown[1].size())) {
                            confirmSelected_ = 0;
                            modal_ = Modal::TakeAll;
                        } else Send({Command::TakeAll});
                        break;
                    case Action::Lock:
                        if (entry && column_ == 0) Send({Command::Lock, 0, entry->index});
                        break;
                    case Action::EquipOrStore:
                        if (view_.mode == Mode::Teammate) {
                            if (entry) Send({Command::ToggleEquip, column_, entry->index});
                        } else Send({Command::YButton});
                        break;
                    case Action::Sort:
                        if (view_.lists.tools) SetOrder(column_, Next(order_[column_], pools_[column_]), pools_[column_], shown);
                        else Send({Command::Sort, column_, 0, 0, static_cast<int>(kTabs[static_cast<std::size_t>(tab_)].engineTab)});
                        break;
                    case Action::Inspect:
                        if (entry) Send({Command::Inspect, column_, entry->index});
                        break;
                    case Action::Exit: Send({Command::Exit}); break;
                    case Action::TransferUnused:
                    case Action::TransferAid: Send({Command::Bulk, 0, 0, static_cast<int>(action)}); break;
                    case Action::ToPlayer: column_ = 0; break;
                    case Action::ToContainer: column_ = 1; break;
                    case Action::Invest: Send({Command::Invest}); break;
                    case Action::None: break;
                }
            }

            // Per-item modals: a stack picks its count first; a barter then confirms the price, and only OK moves
            // the item (transferItem, then the offer is accepted at once).
            void DrawModal(const fo4::Nav& nav) {
                const std::string accept = Label("$ACCEPT"), cancel = Label("$CANCEL");
                if (modal_ == Modal::TakeAll) {
                    const auto header = Label("$Container_ConfirmTakeAll"), ok = Label("$OK");
                    const std::array<const char*, 2> buttons{ok.c_str(), cancel.c_str()};
                    const int chosen = screens::Confirm({.header = header, .buttons = buttons}, confirmSelected_, nav);
                    if (chosen == 0) Send({Command::TakeAll});
                    if (chosen >= 0) modal_ = Modal::None;
                    return;
                }
                if (modal_ == Modal::Quantity) {
                    const auto header = Label("$SETQUANTITY"), max = fusionhud::i18n::Text("$FusionHUD_Max", "MAX");
                    const int maxValue = pending_.confirm ? MaxQuantity(pending_.unitPrice, quantity_.maximum, pending_.side == 1, view_.playerCapsValue,
                                                                        view_.otherCapsValue)
                                                          : 0;
                    const auto q = screens::Quantity({.header = header, .accept = accept.c_str(), .cancel = cancel.c_str(), .max = max.c_str(), .maxValue = maxValue},
                                                     quantity_, nav);
                    if (q.changed) Send({Command::Quantity, pending_.side, pending_.index, quantity_.value});
                    if (q.choice == 0) {
                        if (pending_.confirm) modal_ = Modal::Confirm;
                        else Finish();
                    } else if (q.choice == 1) {
                        modal_ = Modal::None;
                    }
                    return;
                }
                const bool buying = pending_.side == 1;
                const auto deal = MakeDeal(pending_.unitPrice, quantity_.value, buying, view_.playerCapsValue, view_.otherCapsValue);
                const auto name = quantity_.value > 1 ? std::format("{} ({})", pending_.name, quantity_.value) : pending_.name;
                std::string warning;
                if (!deal.affordable) warning = Label("$SecureTrade_NotEnoughCaps");
                else if (deal.vendorShort) {
                    warning = Label("$VendorCapsShort");
                    if (const auto at = warning.find("{1}"); at != std::string::npos) warning.replace(at, 3, std::to_string(view_.otherCapsValue));
                }
                const auto header = Label(buying ? "$CONFIRMPURCHASE" : "$CONFIRMSALE");
                const auto ok = Label("$OK");
                const std::array<const char*, 2> buttons{ok.c_str(), cancel.c_str()};
                const int chosen = screens::Confirm({.header = header,
                                                     .item = name,
                                                     .value = std::to_string(deal.total),
                                                     .currency = view_.barter && fnvui::BarterText("sInventoryCaps") ? "" : "currency.caps",
                                                     .warning = warning,
                                                     .buttons = buttons,
                                                     .disabled = deal.affordable ? -1 : 0},
                                                    confirmSelected_, nav);
                if (chosen == 0) Finish();
                else if (chosen == 1) modal_ = Modal::None;
            }

            void Finish() {
                Send({Command::Transfer, pending_.side, pending_.index, quantity_.value});
                if (view_.barter) Send({Command::Complete});
                modal_ = Modal::None;
            }

            // Engine objects stay on the game side; the renderer publishes only selection and geometry.
            void Report(const std::array<std::vector<std::size_t>, 2>& shown, std::optional<screens::PreviewSlot> slot) {
                const auto at = Selected(column_, shown);
                Selection now;
                if (at) now = {column_, view_.entries[column_][*at].index};
                const bool changed = now != reported_;
                reported_ = now;
                std::lock_guard lock(g_mutex);
                g_previewRequest = {view_.session, now, slot};
                g_selection = now;
                if (changed && now.side >= 0) g_requests.push_back({Command::Focus, now.side, now.index, Clock::now() < quietFocus_ ? 1 : 0});
            }

            Snapshot view_;
            std::uint64_t session_{~0ull};
            std::array<screens::ListModel, 2> lists_;
            int column_{1};
            int tab_{};
            Selection reported_{};
            Clock::time_point quietFocus_{};
            std::array<Order, 2> order_{};
            std::array<std::string, 2> query_;
            std::array<bool, 2> keyringOpen_{};
            std::array<std::size_t, 2> page_{};
            std::array<std::optional<std::uint32_t>, 2> keep_;
            std::array<std::vector<Sort>, 2> pools_;
            struct Pending {
                int side{};
                std::uint32_t index{};
                std::string name;
                int unitPrice{-1};
                bool confirm{};
            } pending_;
            enum class Modal { None, Quantity, Confirm, TakeAll } modal_{Modal::None};
            Quantity quantity_;
            int confirmSelected_{};
        };

        fusionui::Client& Window() {
            static class Window window;
            return window;
        }

        bool Blocked(RE::ContainerMenuBase& menu) {
            return menu.suppressed || !menu.OnStack() || MenuAboveOpen(OpenMenusAbove());
        }

        void ResetState(RE::ContainerMenuBase* menu) {
            ClosePreview();
            static std::uint64_t sessions{};
            g_state.menu = menu;
            g_state.session = ++sessions;
            g_state.leased = false;
            g_state.code = Value();
            g_state.failed = false;
            g_state.dirty = true;
            g_state.sizes = {};
            g_state.card = {};
            g_state.snapshot = {};
            g_state.bulk.reset();
            g_state.opener = {};
            std::lock_guard lock(g_mutex);
            g_requests.clear();
            g_selection = {};
            g_previewRequest = {};
        }

        void UpdatePreview(RE::ContainerMenuBase& menu) {
            PreviewRequest request;
            {
                std::lock_guard lock(g_mutex);
                request = g_previewRequest;
            }
            if (request.session != g_state.session || !request.slot || request.selection.side < 0 || !fusionui::Available()) {
                g_preview.Hide();
                return;
            }
            const auto slot = *request.slot;
            if (!std::isfinite(slot.x) || !std::isfinite(slot.y) || !std::isfinite(slot.size) || slot.x < 0 || slot.x > 1 || slot.y < 0 ||
                slot.y > 1 || slot.size <= 0 || slot.size > 1) {
                g_preview.Hide();
                return;
            }
            const bool inContainer = request.selection.side == 1;
            const auto* entry = menu.GetInventoryItemByListIndex(inContainer, request.selection.index);
            const auto* inventory = RE::BGSInventoryInterface::GetSingleton();
            if (!entry || !inventory || entry->stackIndex.empty()) {
                g_preview.Hide();
                return;
            }
            const auto owner = OwnerOf(*entry);
            auto* list = owner ? owner->inventoryList : nullptr;
            if (!list) {
                g_preview.Hide();
                return;
            }
            RE::TESBoundObject* object{};
            RE::BSTSmartPointer<RE::ExtraDataList> extra;
            {
                RE::BSAutoReadLock lock{list->rwLock};
                const auto* item = inventory->RequestInventoryItem(entry->invHandle.id);
                const auto* stack = item ? StackAt(*item, entry->stackIndex.front()) : nullptr;
                if (item && stack) {
                    object = item->object;
                    extra = stack->extra;
                }
            }
            if (!object) {
                g_preview.Hide();
                return;
            }
            // A new selection swaps the model in the live manager, as vanilla's ShowCurrent3D does: a renderer and manager
            // built per selection left the preview empty for frames on every step.
            g_previewExtra = extra;
            const FUSIONHUD_ItemSubject subject{sizeof(FUSIONHUD_ItemSubject), object, extra.get(), owner.get(),
                                                menu.containerRef.get().get(), entry->stackIndex.front(), inContainer,
                                                FUSIONHUD_LIST_TRANSFER};
            const auto size = std::min(slot.size, pull::ItemRowOf(subject).previewSize.value_or(slot.size));
            g_preview.Show(object, g_previewExtra.get(), slot.x, slot.y, kRenderer, RE::UI_DEPTH_PRIORITY::kStandard3DModel, size);
            g_preview.Display();
        }

        void Update(RE::ContainerMenuBase& menu, bool barter) {
            if (g_state.menu != &menu) ResetState(&menu);
            if (!RE::UI::GetSingleton() || !menu.menuObj.IsObject() || !menu.uiMovie) {
                ClosePreview();
                ClearPreviewSlot();
                return;
            }
            if (!Enabled() || g_state.failed) {
                Release(menu);
                return;
            }
            std::vector<Request> requests;
            {
                std::lock_guard lock(g_mutex);
                requests.swap(g_requests);
            }
            for (const auto& request : requests) {
                if (!g_state.leased) break;
                Run(menu, barter, request);
                g_state.dirty = true;
            }
            Lease(menu);
            WrapShow3D(menu);
            const bool loading = g_preview.Loading();
            if (!loading) g_previewIdle = Clock::now();
            itemicons::Defer(preview::IconsWaitUntil(loading, g_previewIdle));
            itemicons::Tick();
            if (g_state.bulk && g_state.code.IsObject()) StepBulk(menu, g_state.code);
            Build(menu, barter);
            auto& window = Window();
            if (Blocked(menu)) {
                ClosePreview();
                ClearPreviewSlot();
                fusionui::Close(window);
                g_state.opener = {};
                return;
            }
            if (g_state.opener.Step(window) == Opener::State::Failed) {
                spdlog::warn("transfer: FusionUI could not open the window; {} keeps its own movie", menu.menuName.c_str());
                g_state.failed = true;
                Release(menu);
                return;
            }
            if (g_state.leased && fusionui::IsOpen(window)) UpdatePreview(menu);
            else ClosePreview();
        }

        void Removed(RE::ContainerMenuBase& menu) {
            if (g_state.menu != &menu) return;
            fusionui::Close(Window());
            buttonbar::OwnHints(menu.menuName.c_str(), false);
            ResetState(nullptr);
        }

        using InventoryRows = void (*)(RE::ContainerMenuBase*, RE::InventoryUserUIInterface&, RE::BSTArray<const RE::TESBoundObject*>&, Value&,
                                       void*, bool);
        InventoryRows g_inventoryRows{};
        REL::Relocation<void (*)(RE::BarterMenu*, std::uint32_t, std::uint32_t, bool)> g_transferBarterItem;
        thread_local RE::BarterMenu* g_activeBarterTransfer{};

        void UpdateInventoryRows(RE::ContainerMenuBase* menu, RE::InventoryUserUIInterface& inventory, RE::BSTArray<const RE::TESBoundObject*>& partial,
                                 Value& rows, void* validation, bool inContainer) {
            if (menu == g_activeBarterTransfer && partial.empty() && !inventory.entriesInvalid && rows.IsArray()) {
                const auto realRows = inventory.stackedEntries.size();
                // Vanilla splices tentative rows at the front after this helper; remove their old prefix
                // and keep the real entries and their handles.
                if (rows.GetArraySize() >= realRows &&
                    (rows.GetArraySize() == realRows || rows.RemoveElements(0, static_cast<std::int32_t>(rows.GetArraySize() - realRows))))
                    return;
            }
            g_inventoryRows(menu, inventory, partial, rows, validation, inContainer);
        }

        void TransferBarterItem(RE::BarterMenu* menu, std::uint32_t index, std::uint32_t count, bool fromContainer) {
            const auto previous = std::exchange(g_activeBarterTransfer, menu);
            g_transferBarterItem(menu, index, count, fromContainer);
            g_activeBarterTransfer = previous;
        }

        // The container or barter menu stops advancing under the pause menu and console, so Update's blocking check never runs; it reopens after.
        class PauseWatch final : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                if (event.opening && (event.menuName == RE::PauseMenu::MENU_NAME || event.menuName == RE::Console::MENU_NAME) && g_state.menu) {
                    ClosePreview();
                    fusionui::Close(Window());
                    g_state.opener = {};
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        } g_pauseWatch;

        // Vendors and containers share the window; each menu keeps its own vfuncs.
        template <class Menu>
        struct Hooks {
            static inline REL::Relocation<void (*)(Menu*, float, std::uint64_t)> advance;
            static inline REL::Relocation<void (*)(Menu*)> removed;

            static void Advance(Menu* menu, float delta, std::uint64_t time) {
                advance(menu, delta, time);
                Update(*menu, std::is_same_v<Menu, RE::BarterMenu>);
            }
            static void Remove(Menu* menu) {
                Removed(*menu);
                removed(menu);
            }
            static void Install() {
                REL::Relocation<std::uintptr_t> table{Menu::VTABLE[0]};
                ArmAndWrite(table, 0x04, advance, Advance);
                ArmAndWrite(table, 0x0C, removed, Remove);
            }
        };
    }

    void Install() {
        if (!RE::UI::GetSingleton()) return;
        fusionui::Register(Window(), {.name = "FusionHUDTransfer", .modal = true, .pausesGame = false});
        if (fusionframework::hooks::Install({ids::Barter::UpdateInventoryRows, reinterpret_cast<void*>(&UpdateInventoryRows),
                                             reinterpret_cast<void**>(&g_inventoryRows)},
                                            "transfer")) {
            REL::Relocation<std::uintptr_t> table{RE::BarterMenu::VTABLE[0]};
            ArmAndWrite(table, 0x15, g_transferBarterItem, TransferBarterItem);
        }
        Hooks<RE::ContainerMenu>::Install();
        Hooks<RE::BarterMenu>::Install();
        RE::UI::GetSingleton()->RegisterSink<RE::MenuOpenCloseEvent>(&g_pauseWatch);
        spdlog::info("transfer: hooked to ContainerMenu and BarterMenu ([Transfer] bEnabled)");
    }
}
