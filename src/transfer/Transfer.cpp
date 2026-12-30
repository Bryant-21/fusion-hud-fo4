#include "pch.h"
#include "repair/VendorSwitch.h"
#include "fusionui/screens/ConditionCards.h"
#include "transfer/Transfer.h"
#include "transfer/Preview.h"
#include "transfer/core/TransferRules.h"
#include "fnvui/FnvUi.h"
#include "GameIDs.h"
#include "client/InputMap.h"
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
#include "hud/Keybinds.h"
#include "hud/Pull.h"
#include "hud/Settings.h"
#include "hud/UiText.h"
#include "inspect/Inspect.h"
#include "lists/ItemSorter.h"
#include "lists/Lists.h"
#include "lists/Parts.h"
#include "lockterm/Stock.h"
#include "messagebox/QuickConfirm.h"
#include "pipboy/Parts.h"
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
        constexpr auto kBulkStep = std::chrono::milliseconds(50);
        constexpr auto kBulkWait = std::chrono::seconds(2);  // a list that never refreshes ends the run

        struct Request {
            Command command;
            int side{};
            std::uint32_t index{};
            int count{};
            int tab{};
            std::string query;  // Bulk: the player panel's search
        };

        struct ListOptions {
            bool tools{true}, columns{true}, search{true}, icons{true}, remember{true}, descending{};
            Sort sort{Sort::Game};
            fusionhud::lists::Options shared;
        };

        struct Lists {
            std::uint64_t revision{};
            std::array<std::vector<Entry>, 2> entries;
            std::array<std::vector<screens::Item>, 2> rows;
        };

        // Native Equipment Condition's trader repair. It puts its button and its sign on the stock movie, which this window
        // hides. Both go by name: a replaced BarterMenu.swf has buttons of its own that mean nothing here.
        constexpr const char* kModButton = "NECRepairButton";
        constexpr std::string_view kModSign = "NEC_TraderSign";
        struct ModButton {
            std::string label;  // empty while the mod hides it
            bool enabled{};
            bool operator==(const ModButton&) const = default;
        };

        // Built on the main thread and handed to the render thread whole.
        struct Snapshot {
            std::uint64_t revision{};
            std::uint64_t session{};
            vendors::Service service;
            std::uint32_t repairVendor{};
            bool barter{};
            Mode mode{};
            std::shared_ptr<const Lists> table;
            std::vector<std::string> tabs;
            std::vector<std::string> playerTitles, otherTitles;
            std::vector<std::pair<std::string, std::string>> labels;
            std::string playerWeight, otherWeight, playerCaps, otherCaps, status;
            std::string notice;  // a provider's line after the container's name (transferNotice)
            float otherCapacity{};  // a provider's weight limit for the container (containerCapacity)
            std::optional<ModButton> modButton;
            std::int64_t playerCapsValue{}, otherCapsValue{};
            bool offers{};  // [Transfer] sTrade = barter when the vendor opened
            messagebox::quick::Options quick;  // [MessageBoxes] bQuickConfirm
            Offer offer;
            std::array<std::array<int, kTabs.size()>, 2> sorts{};
            bool playerHasJunk{}, equippable{}, equipped{}, lockable{}, bulkBusy{}, canInvest{};
            int cardSide{-1};
            std::uint32_t cardIndex{};
            screens::Item card;
            float cardThreshold{};
            ListOptions lists;
            std::array<Order, 2> orders{};
        };

        struct Selection {
            int side{-1};
            std::uint32_t index{};
            bool operator==(const Selection&) const = default;
        };

        std::mutex g_mutex;
        std::shared_ptr<const Snapshot> g_shared;
        std::vector<Request> g_requests;
        Selection g_selection;
        // List indices of drawn rows still waiting for their icon render.
        std::array<std::vector<std::uint32_t>, 2> g_drawnPending;
        bool g_rowsHooked{};
        struct PreviewRequest {
            std::uint64_t session{};
            Selection selection;
            std::optional<screens::PreviewSlot> slot;
        } g_previewRequest;

        Preview g_preview;
        RE::BSTSmartPointer<RE::ExtraDataList> g_previewExtra;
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

        // TRANSFER UNUSED / TRANSFER AID / Store All in progress: one row per list rewrite until none is left.
        struct Bulk {
            Action preset{};
            std::size_t tab{kInventoryTab};
            std::string query;
            BulkRun run;
            int steps{};
            bool rewrite{};  // the engine has not rewritten its list since the last step
            Clock::time_point next{}, deadline{};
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
            bool panelsDirty{};
            bool listRewritten{};
            RowOptions rowOptions{};
            std::uint64_t rowsRevision{};
            Clock::time_point nextRows{}, nextCard{};
            std::array<std::uint32_t, 2> sizes{};
            std::array<std::vector<std::uint32_t>, 2> iconsAsked;
            std::uint64_t iconRevision{};
            Selection card{};
            Snapshot snapshot;
            std::optional<Bulk> bulk;
            Opener opener;
            RE::ObjectRefHandle repairTarget{};
            int pickpocketCount{-1};  // the quantity box's count for the selection; -1 is the whole row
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
                    .remember = shared.remember, .descending = shared.descending, .sort = shared.sort, .shared = shared};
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

        // ContainerMenu::UpdateItemPickpocketInfo's odds, taken from the same inputs: the engine only hands them to the
        // hidden movie's text fields, which did not reach the window.
        std::optional<std::uint32_t> PickpocketChance(RE::ContainerMenuBase& menu, bool inContainer, std::uint32_t index, int count) {
            const auto stack = StackOf(menu, inContainer, index);
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto target = menu.containerRef.get();
            auto* actor = target ? target->As<RE::Actor>() : nullptr;
            auto* values = RE::ActorValue::GetSingleton();
            if (!stack.item || !player || !actor || !values) return std::nullopt;
            using Plants = bool (*)(RE::ContainerMenuBase*, RE::BGSInventoryItem*);
            static REL::Relocation<Plants> plants{ids::Pickpocket::ShouldPlantExplosiveWeapon};
            if (plants(&menu, stack.item)) count = 1;
            else if (count < 0) {
                count = 0;
                for (const auto at : stack.entry->stackIndex)
                    if (const auto* part = StackAt(*stack.item, at)) count += static_cast<int>(part->GetCount());
            }
            using Steal = std::uint32_t (*)(RE::BGSInventoryInterface*, const std::uint32_t&, std::uint32_t, RE::TESObjectREFR*, std::int32_t, bool);
            static REL::Relocation<Steal> steal{ids::Pickpocket::GetStealValue};
            const auto value = steal(RE::BGSInventoryInterface::GetSingleton(), stack.entry->invHandle.id, stack.stackIndex, target.get(), count, inContainer);
            const float weight = RE::TESWeightForm::GetFormWeight(stack.item->object, nullptr) * static_cast<float>(count);
            return RE::AIFormulas::ComputePickpocketSuccess(player->GetActorValue(*values->agility), actor->GetActorValue(*values->perception),
                                                            static_cast<std::int32_t>(std::max(value, 1u)), weight, player, actor, stack.item->object,
                                                            !inContainer);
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

        std::uint32_t Caps(RE::TESObjectREFR* ref) {
            auto* caps = RE::TESForm::GetFormByID(0x0000000F);
            std::uint32_t count{};
            if (ref && caps) ref->GetItemCount(count, caps, false);
            return count;
        }

        Offer ReadOffer(RE::BarterMenu& menu) {
            // The engine returns a 32-bit int, so a balance in the player's favor is positive in CommonLib's 64-bit type.
            const auto owed = static_cast<std::int32_t>(menu.GetCapsOwedByPlayer());
            return MakeOffer(!menu.barteredItems.empty(), owed, Caps(RE::PlayerCharacter::GetSingleton()), Caps(menu.containerRef.get().get()));
        }

        // DoItemTransfer ignores a transfer while the engine's list is invalid, and each transfer invalidates it: a run moves
        // one row per list rewrite, once the rows were read again after it. Without the rows hook, two row polls stand in.
        void StepBulk(RE::ContainerMenuBase& menu, Value& code) {
            auto& bulk = *g_state.bulk;
            const auto now = Clock::now();
            const bool waiting = bulk.rewrite || now < bulk.next || g_state.dirty || !g_state.snapshot.table ||
                                 menu.playerInv.entriesInvalid || !menu.partialPlayerUpdateList.empty();
            if (waiting && now < bulk.deadline) return;
            std::optional<std::size_t> at;
            if (!waiting && BulkMode(g_state.snapshot.mode)) {
                const auto& player = g_state.snapshot.table->entries[0];
                at = NextBulk(player, BulkRows(player, {bulk.preset, bulk.tab, bulk.query}), bulk.run);
            }
            if (!at || ++bulk.steps > kMaxBulkSteps) {
                spdlog::info("transfer: bulk transfer done after {} steps, {} refused{}", bulk.steps - (at ? 1 : 0), bulk.run.skip,
                             waiting ? "; the list did not refresh" : "");
                g_state.bulk.reset();
                g_state.dirty = true;
                return;
            }
            const auto& row = g_state.snapshot.table->entries[0][*at];
            bulk.rewrite = g_rowsHooked;
            bulk.next = now + (g_rowsHooked ? kBulkStep : 2 * kRowsInterval);
            bulk.deadline = now + kBulkWait;
            g_state.listRewritten = false;  // only a rewrite after this transfer counts
            Value args[]{Value(row.index), Value(static_cast<std::uint32_t>(row.count)), Value(false)};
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
                case Command::AcceptTrade: {
                    if (!barter) break;
                    auto& barterMenu = static_cast<RE::BarterMenu&>(menu);
                    if (ReadOffer(barterMenu).Acceptable()) barterMenu.CompleteTrade();
                    else spdlog::warn("transfer: the offer changed and can't be accepted");
                    break;
                }
                case Command::ResetTrade:
                    if (barter) static_cast<RE::BarterMenu&>(menu).ClearTradingData();
                    break;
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
                case Command::Focus:
                    g_state.pickpocketCount = -1;
                    if (request.count == 0) PlaySound(code, "UIMenuFocus");  // count 1: the selection moved with a tab change
                    break;
                case Command::Quantity:
                    g_state.pickpocketCount = request.count;
                    if (request.count >= 0) PlaySound(code, "UIMenuQuantity");  // -1: the picker closed, odds for the whole stack
                    break;
                case Command::Inspect: Inspect(menu, inContainer, request.index); break;
                case Command::Bulk:
                    if (!barter && !g_state.bulk) {
                        const auto preset = static_cast<Action>(request.count);
                        g_state.bulk = Bulk{preset, static_cast<std::size_t>(request.tab), request.query};
                        g_state.bulk->deadline = Clock::now() + kBulkWait;
                        spdlog::info("transfer: bulk {}", preset == Action::TransferUnused ? "unused ammo" : preset == Action::StoreAll ? "store all" : "aid");
                    }
                    break;
                case Command::Repair: {
                    if (!barter) break;
                    const auto vendor = static_cast<RE::BarterMenu&>(menu).vendorActor.get();
                    const auto& owner = g_state.snapshot.service.owner;
                    if (!vendor || vendor->GetFormID() != g_state.snapshot.repairVendor || owner.empty() ||
                        vendors::Find(vendor.get(), owner).owner.empty()) break;
                    g_state.repairTarget = vendor->GetHandle();
                    if (!code.Invoke("exitMenu")) g_state.repairTarget = {};
                    break;
                }
                case Command::Exit: code.Invoke("exitMenu"); break;
                case Command::Invest:
                    if (barter) code.Invoke("confirmInvest");
                    break;
                case Command::ModButton:
                    if (auto button = lockterm::stock::Member(menu.menuObj, kModButton); button.IsObject()) button.Invoke("onTextClick");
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
                entry.armor = itemtint::ArmorPiece(object);
                entry.foodWater = pipboy::core::IsFoodOrDrink(pipboy::itemclass::FactsOf(object));
                entry.key = object->Is(RE::ENUM_FORM_ID::kKEYM);
                entry.unusedAmmo = object->Is(RE::ENUM_FORM_ID::kAMMO) && !facts.usedAmmo.contains(object);
                if (const auto* aid = object->As<RE::AlchemyItem>()) entry.spareAid = !aid->HasKeywordString("ObjectTypeStimpak");
                if (lists.icons) {
                    entry.iconKey = extra.icon;
                    if (const auto tag = itemsorter::IconKey(object, sorted); entry.iconKey.empty() && !tag.empty()) entry.iconRuns = itemicons::Find(tag).runs;
                    if (entry.iconKey.empty() && entry.iconRuns.empty() && object->Is(RE::ENUM_FORM_ID::kAMMO)) entry.iconKey = "item.type.ammo";
                    if (entry.iconKey.empty() && entry.iconRuns.empty() && object->Is(RE::ENUM_FORM_ID::kNOTE)) entry.iconKey = "item.type.holotape";
                    if (entry.iconKey.empty() && entry.iconRuns.empty() && !extra.art.empty())
                        if (const auto icon = pull::IconFor(extra.art); icon && !icon->pending) entry.iconRuns = icon->runs;
                    if (entry.iconKey.empty() && entry.iconRuns.empty()) {
                        // The render is asked for once the row is drawn (RequestDrawnIcons); the base form's icon stands in.
                        const auto key = itemicons::Key(*object, stack.stack->extra.get(), false);
                        if (auto found = itemicons::Find(key); !found.pending) entry.iconRuns = std::move(found.runs);
                        else {
                            entry.iconRender = key;
                            if (object->As<RE::TESObjectWEAP>() || object->As<RE::TESObjectARMO>()) entry.iconRuns = itemicons::ListRuns(object->formID, true);
                        }
                    }
                    entry.iconKind = itemsorter::GlyphOf(object, sorted);
                    if (entry.iconKey.empty()) entry.iconKey = hovercard::GlyphIcon(entry.iconKind);
                }
                if (lists.tools) entry.stats = fusionhud::lists::StackStats(*stack.item, stack.stackIndex, extra.weight, menu.uiMovie.get());
                if (lists.tools && lists.shared.favoriteNumbers) entry.favoriteKey = fusionhud::lists::FavoriteKey(stack.stack->extra.get());
                if (lists.tools && lists.shared.radBadge) entry.radBadge = fusionhud::lists::RadBadge(object);
            }
            // Vendor rows carry their price; BarterMenu's GetItemValue is the barter price of one item.
            if (barter) {
                entry.value = static_cast<int>(menu.GetItemValue(index, inContainer));
                const auto& barterMenu = static_cast<RE::BarterMenu&>(menu);
                entry.offered = index < (inContainer ? barterMenu.containerTentativeInv : barterMenu.playerTentativeInv).stackedEntries.size();
            }
            if (lists.tools) {
                if (barter) entry.stats.value = entry.value >= 0 ? entry.value : -1;
                SetCount(entry.stats, DisplayCount(entry));
            }
            return entry;
        }

        std::string Weight(RE::TESObjectREFR* ref, float capacity = 0.0F) {
            if (!ref) return {};
            if (auto* actor = ref->As<RE::Actor>()) capacity = actor->GetActorValue(*RE::ActorValue::GetSingleton()->carryWeight);
            return WeightText(ref->GetWeightInContainer(), capacity);
        }

        std::optional<ModButton> ReadModButton(const Value& menuObj) {
            const auto button = lockterm::stock::Member(menuObj, kModButton);
            if (!button.IsObject()) return std::nullopt;
            if (!Flag(button, "ButtonVisible")) return ModButton{};
            return ModButton{hintbar::Label(Text(button, "ButtonText"), Translate), !Flag(button, "ButtonDisabled")};
        }

        // Every shown text field in the clip, as one line.
        void AddText(const Value& clip, std::string& line) {
            if (!Flag(clip, "visible")) return;
            if (!clip.HasMember("htmlText")) return lockterm::stock::ForEachChild(clip, [&](const Value& child) { AddText(child, line); });
            line = OneLine(line + ' ' + Text(clip, "text"));
        }

        std::string ModSign(const Value& menuObj) {
            std::string line;
            // Beside the vendor's list or on it, as the mod finds room.
            for (const auto& parent : {menuObj, lockterm::stock::Member(menuObj, "ContainerInventory_mc")})
                lockterm::stock::ForEachChild(parent, [&](const Value& child) {
                    if (line.empty() && Text(child, "name").starts_with(kModSign)) AddText(child, line);
                });
            return line;
        }

        void ReadPanels(RE::ContainerMenuBase& menu, bool barter, const Selection& selection, Snapshot& snapshot) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto container = menu.containerRef.get();
            snapshot.playerWeight = Weight(player);
            const auto playerCaps = Caps(player);
            snapshot.playerCaps = std::to_string(playerCaps);
            snapshot.playerCapsValue = playerCaps;
            snapshot.otherWeight = Weight(container.get(), snapshot.otherCapacity);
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
                // stands in while an offer may change that field, and for a movie without it.
                Value inventory, field;
                snapshot.offer = ReadOffer(static_cast<RE::BarterMenu&>(menu));
                const auto shown = !snapshot.offer.pending && menu.menuObj.GetMember("ContainerInventory_mc", &inventory) && inventory.GetMember("VendorCaps_tf", &field)
                                       ? transfer::Number(Text(field, "text"))
                                       : std::nullopt;
                snapshot.otherCapsValue = shown ? static_cast<std::int64_t>(*shown) : static_cast<std::int64_t>(Caps(container.get()));
                snapshot.otherCaps = std::to_string(snapshot.otherCapsValue);
            }
            snapshot.status = barter ? ModSign(menu.menuObj) : std::string{};
            if (barter) snapshot.modButton = ReadModButton(menu.menuObj);
            if (snapshot.mode == Mode::Pickpocket && selection.side >= 0)
                if (const auto chance = PickpocketChance(menu, selection.side == 1, selection.index, g_state.pickpocketCount))
                    snapshot.status = std::format("{}% {}", *chance, Translate(selection.side == 1 ? "$TO STEAL" : "$TO PLACE"));
        }

        std::string ContainerName(RE::ContainerMenuBase& menu, bool barter) {
            if (barter)
                if (const auto vendor = static_cast<RE::BarterMenu&>(menu).vendorActor.get())
                    if (const char* name = vendor->GetDisplayFullName()) return name;
            const auto container = menu.containerRef.get();
            const char* name = container ? container->GetDisplayFullName() : nullptr;
            return name ? name : "";
        }

        std::string Notice(RE::ContainerMenuBase& menu) {
            const auto container = menu.containerRef.get();
            if (!container) return {};
            for (const auto& entry : providers::Snapshot()) {
                const auto line = providers::Call<&FUSIONHUD_Provider::transferNotice>(entry, "transferNotice", static_cast<const void*>(container.get()));
                if (line && *line && **line) return *line;
            }
            return {};
        }

        float Capacity(RE::ContainerMenuBase& menu) {
            const auto container = menu.containerRef.get();
            if (!container) return 0.0F;
            for (const auto& entry : providers::Snapshot())
                if (const auto limit = providers::Call<&FUSIONHUD_Provider::containerCapacity>(entry, "containerCapacity", static_cast<const void*>(container.get()));
                    limit && *limit > 0.0F)
                    return *limit;
            return 0.0F;
        }

        // A transfer invalidates both lists until the engine's queued update; meanwhile every row resolves to no item.
        bool ListsPending(const RE::ContainerMenuBase& menu) { return menu.playerInv.entriesInvalid || menu.containerInv.entriesInvalid; }

        void Build(RE::ContainerMenuBase& menu, bool barter) {
            auto& s = g_state;
            auto& snapshot = s.snapshot;
            if (snapshot.table && snapshot.session == s.session && ListsPending(menu)) return;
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
            const auto options = Options();
            const RowOptions rowOptions{options.tools, options.icons, options.shared.favoriteNumbers, options.shared.radBadge};
            const bool rows = !snapshot.table || snapshot.session != s.session ||
                              RowsNeeded({.dirty = s.dirty, .resized = sizes != s.sizes, .optionsChanged = rowOptions != s.rowOptions,
                                          .listRewritten = s.listRewritten, .hooked = g_rowsHooked, .intervalPassed = now >= s.nextRows});
            const bool card = rows || wanted != s.card || now >= s.nextCard;
            if (!rows && !card && !s.panelsDirty) return;
            if (snapshot.session != s.session) {
                snapshot = {};
                snapshot.session = s.session;
                snapshot.barter = barter;
                if (barter) {
                    const auto vendor = static_cast<RE::BarterMenu&>(menu).vendorActor.get();
                    snapshot.service = vendors::Find(vendor.get());
                    if (!snapshot.service.owner.empty()) snapshot.repairVendor = vendor->GetFormID();
                }
                snapshot.offers = barter && settings::Effective()->GetString("Transfer", "sTrade", "instant") == "barter";
                snapshot.quick = messagebox::quick::Read();
                const auto name = ContainerName(menu, barter);
                if (!barter) {
                    snapshot.notice = Notice(menu);
                    snapshot.otherCapacity = Capacity(menu);
                }
                for (std::size_t tab = 0; tab < kTabs.size(); ++tab) {
                    snapshot.tabs.push_back(TabLabel(tab, Translate));
                    snapshot.playerTitles.push_back(PlayerTitle(tab, Translate));
                    snapshot.otherTitles.push_back(OtherTitle(tab, name, Translate));
                }
                for (const auto& [key, english] : kTexts) snapshot.labels.emplace_back(std::string(key), HintLabel(key, Translate));
                for (std::size_t side = 0; side < 2; ++side) snapshot.orders[side] = StartOrder(side, options);
            }
            const auto facts = ReadFacts(rows);
            snapshot.lists = facts.lists;
            if (rows) {
                auto lists = std::make_shared<Lists>();
                lists->revision = ++s.rowsRevision;
                for (std::uint32_t side = 0; side < 2; ++side) {
                    auto& entries = lists->entries[side];
                    auto& items = lists->rows[side];
                    entries.reserve(sizes[side]);
                    items.reserve(sizes[side]);
                    for (std::uint32_t i = 0; i < sizes[side]; ++i) {
                        Value row;
                        if (!arrays[side].GetElement(i, &row) || !row.IsObject()) continue;
                        entries.push_back(ReadEntry(menu, row, side == 1, i, barter, facts));
                        items.push_back(RowItem(entries.back()));
                    }
                }
                snapshot.table = std::move(lists);
                ReadPanels(menu, barter, wanted, snapshot);
                s.sizes = sizes;
                s.rowOptions = rowOptions;
                if (s.bulk && s.listRewritten) s.bulk->rewrite = false;
                s.listRewritten = false;
                s.dirty = false;
                s.nextRows = now + kRowsInterval;
            } else if (s.panelsDirty) ReadPanels(menu, barter, wanted, snapshot);
            s.panelsDirty = false;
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
                        auto item = inspect::StackCard(info, subject, Text(row, "text"), count, snapshot.cardThreshold);
                        const auto base = RowItem(entry);
                        item.name = base.name;
                        item.legendaryStars = std::max(item.legendaryStars, base.legendaryStars);
                        item.unique = base.unique;
                        item.equipped = base.equipped;
                        item.favorite = base.favorite;
                        item.favoriteKey = base.favoriteKey;
                        item.tagged = base.tagged;
                        item.quest = base.quest;
                        item.radBadge = base.radBadge;
                        item.locked = base.locked;
                        item.disabled = base.disabled;
                        item.rowMeter = base.rowMeter;
                        item.iconKey = base.iconKey;
                        item.iconRuns = base.iconRuns;
                        item.value = static_cast<int>(menu.GetItemValue(wanted.index, inContainer));
                        if (facts.lists.tools) {
                            const bool hasDps = std::ranges::any_of(item.stats, [](const screens::StatRow& stat) { return stat.label == "DPS"; });
                            for (auto& extra : fusionhud::lists::CardExtras(facts.lists.shared, entry.stats, stack.item->object, hasDps))
                                item.stats.push_back({.label = std::move(extra.label), .value = std::move(extra.value)});
                        }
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
            ++snapshot.revision;
            auto published = std::make_shared<const Snapshot>(snapshot);
            std::lock_guard lock(g_mutex);
            g_shared = std::move(published);
        }

        // The Keybindings id of an action's shortcut; the list's own navigation (Transfer, Exit, LT / RT) has none.
        const char* ActionKey(Action action) {
            switch (action) {
                case Action::TakeAll: return "transferTakeAllKey";
                case Action::StoreAll: return "transferStoreAllKey";
                case Action::EquipOrStore:
                case Action::TransferUnused:
                case Action::TransferAid: return "transferEquipKey";
                case Action::Inspect: return "transferInspectKey";
                case Action::Sort: return "transferSortKey";
                case Action::AcceptTrade: return "tradeAcceptKey";
                case Action::ResetTrade: return "tradeResetKey";
                case Action::Invest: return "tradeInvestKey";
                case Action::ModButton: return "transferModKey";
                case Action::Repair: return "transferRepairKey";
                case Action::Lock: return "lockItemKey";
                default: return nullptr;
            }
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
                case FUSIONUI_PAD_START: return ImGuiKey_GamepadStart;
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
                    if (g_shared) view_ = g_shared;
                }
                if (!view_ || !view_->table || view_->tabs.size() != kTabs.size()) {
                    ClearPreviewSlot();
                    return;
                }
                if (view_->session != session_) Reset();
                const bool barter = view_->barter;
                const auto& lists = view_->lists;
                const auto& table = *view_->table;
                const bool tools = lists.tools;
                // A converted FNV mod that renames the currency (sInventoryCaps "Denarii") prices in it: no cap on the rows.
                const auto currency = barter ? fnvui::BarterText("sInventoryCaps") : std::nullopt;
                auto& shown = shown_;
                auto& items = items_;
                for (std::size_t side = 0; side < 2; ++side) {
                    const auto& entries = table.entries[side];
                    PanelKey key{.rows = table.revision,
                                 .tab = static_cast<std::size_t>(tab_),
                                 .barter = barter,
                                 .order = tools ? order_[side] : Order{},
                                 .query = tools && lists.search ? query_[side] : std::string{},
                                 .keyring = tools && FoldsKeys(side),
                                 .keyringOpen = keyringOpen_[side],
                                 .page = page_[side],
                                 .plainCurrency = currency.has_value(),
                                 .columns = lists.shared.columns,
                                 .pageSize = lists.shared.pageSize,
                                 .cells = tools && lists.columns,
                                 .iconColors = lists.shared.iconColors};
                    if (key != panelKeys_[side]) {
                        shown[side] = Arrange(entries, key.tab, barter, {key.order, key.query, key.keyring, key.keyringOpen});
                        std::vector<Stats> stats;
                        int keys{};
                        for (const auto at : shown[side]) {
                            if (at == kKeyringRow) continue;
                            stats.push_back(entries[at].stats);
                            if (entries[at].key) keys += DisplayCount(entries[at]);
                        }
                        sorts_[side] = Pool(stats, lists.shared.columns);
                        pools_[side] = barter ? BesidePrice(sorts_[side]) : sorts_[side];
                        shownWeight_[side] = TotalWeight(stats);
                        if (side == 0) storeAll_ = BulkRows(entries, {Action::StoreAll, key.tab, key.query}).size();
                        page_[side] %= ColumnPages(pools_[side], lists.shared.pageSize);
                        const auto columns = PageColumns(pools_[side], page_[side], lists.shared.pageSize);
                        items[side].clear();
                        waiting_[side].clear();
                        for (const auto at : shown[side]) {
                            if (at == kKeyringRow) {
                                screens::Item keyring{.name = std::format("[{}] {}", keyringOpen_[side] ? "-" : "+", Label("$KEYRING")), .count = keys, .quest = true};
                                if (key.cells) keyring.cells.assign(columns.size(), "");
                                if (currency) keyring.currency.clear();
                                items[side].push_back(std::move(keyring));
                                waiting_[side].push_back(false);
                                continue;
                            }
                            auto item = table.rows[side][at];
                            item.iconTint = itemtint::OfGlyph(entries[at].iconKind);
                            if (key.cells)
                                for (const auto column : columns)
                                    item.cells.push_back(column == Sort::Ratio
                                                             ? fusionui::core::inventory::ValuePerWeight(static_cast<int>(entries[at].stats.value), entries[at].stats.weight)
                                                             : Cell(entries[at].stats, column));
                            if (currency) item.currency.clear();
                            items[side].push_back(std::move(item));
                            waiting_[side].push_back(!entries[at].iconRender.empty());
                        }
                        key.page = page_[side];
                        panelKeys_[side] = std::move(key);
                    }
                    lists_[side].SetCount(static_cast<int>(items[side].size()));
                    if (keep_[side]) {
                        const auto found = std::ranges::find_if(shown[side], [&](std::size_t at) { return at != kKeyringRow && entries[at].index == *keep_[side]; });
                        if (found != shown[side].end()) lists_[side].Select(static_cast<int>(found - shown[side].begin()));
                        keep_[side].reset();
                    }
                    // Only rows on screen take a finished render, and only their renders are asked for.
                    drawnPending_[side].clear();
                    for (int i = std::max(lists_[side].First(), 0); i < lists_[side].Last(); ++i) {
                        const auto row = static_cast<std::size_t>(i);
                        if (!waiting_[side][row]) continue;
                        const auto& entry = entries[shown[side][row]];
                        if (auto found = itemicons::Find(entry.iconRender); !found.pending) {
                            items[side][row].iconRuns = std::move(found.runs);
                            waiting_[side][row] = false;
                        } else drawnPending_[side].push_back(entry.index);
                    }
                }
                if (table.revision != tabsFor_) {
                    tabsFor_ = table.revision;
                    tabsEnabled_ = TabsWithItems(table.entries[0], table.entries[1], barter);
                    canTransferUnused_ = !BulkRows(table.entries[0], {Action::TransferUnused}).empty();
                    canTransferAid_ = !BulkRows(table.entries[0], {Action::TransferAid}).empty();
                }
                // ContainerMenu.ValidateListHighlight: an emptied panel hands focus to the other one.
                if (items[column_].empty() && !items[1 - column_].empty()) column_ = 1 - column_;
                // The selected row shows the full card for this frame only; the cached row goes back after the menu is drawn.
                struct Swapped {
                    int side;
                    std::size_t row;
                    screens::Item item;
                };
                std::optional<Swapped> swapped;
                if (const auto at = Selected(column_, shown); at && view_->cardSide == column_ && view_->cardIndex == table.entries[column_][*at].index) {
                    const auto row = static_cast<std::size_t>(lists_[column_].Selected());
                    auto& cached = items[column_][row];
                    auto card = view_->card;
                    card.count = cached.count;
                    card.cells = cached.cells;
                    card.iconTint = cached.iconTint;
                    card.iconRuns = cached.iconRuns;
                    heldCard_ = card;
                    swapped = Swapped{column_, row, std::exchange(cached, std::move(card))};
                }

                // Typing in a search field: its letters (W, S, E, Tab, Esc ...) are text, never list or hint keys.
                const bool typing = ImGui::GetIO().WantTextInput;
                auto nav = typing ? fo4::Nav{} : fo4::ReadNav();
                const bool modal = modal_ != Modal::None;
                // View + D-pad Down / Up jumps to the focused list's last / first row, as in the Pip-Boy (Home / End scroll the
                // item card here). View's own hint (Lock, Invest) waits for its release so a jump never fires it.
                const bool viewHeld = ImGui::IsKeyDown(ImGuiKey_GamepadBack);
                if (ImGui::IsKeyPressed(ImGuiKey_GamepadBack, false)) viewTap_ = true;
                else if (!viewHeld && !ImGui::IsKeyReleased(ImGuiKey_GamepadBack)) viewTap_ = false;
                if (viewHeld) {
                    nav.dy = 0;
                    const bool down = ImGui::IsKeyPressed(ImGuiKey_GamepadDpadDown, false), up = ImGui::IsKeyPressed(ImGuiKey_GamepadDpadUp, false);
                    if (!modal && !typing && (down || up)) {
                        auto& list = lists_[static_cast<std::size_t>(column_)];
                        list.Select(down ? list.Count() - 1 : 0);
                        viewTap_ = false;
                    }
                }
                const auto at = Selected(column_, shown);
                const bool locked = column_ == 0 && at && view_->table->entries[0][*at].locked;
                const int sortField = view_->sorts[static_cast<std::size_t>(column_)][static_cast<std::size_t>(tab_)];
                const bool bulk = !view_->bulkBusy && BulkMode(view_->mode);
                const bool gamepad = fusionui::common::ActiveDevice() == FUSIONUI_DEVICE_GAMEPAD;
                const std::string_view containerName = view_->otherTitles[kInventoryTab];
                std::vector<HintSpec> specs =
                    barter ? BarterHints({.containerFocused = column_ == 1, .listEmpty = items[column_].empty(), .locked = locked,
                                          .lockable = view_->lockable, .sortField = sortField, .gamepad = gamepad,
                                          .otherListEmpty = items[1 - column_].empty(), .containerName = containerName,
                                          .canInvest = view_->canInvest, .offers = view_->offers, .offer = view_->offer,
                                          .offeredRow = at && table.entries[column_][*at].offered,
                                          .acceptKey = fusionui::fo4::AcceptKeyName()})
                           : ContainerHints({.mode = view_->mode,
                                             .containerFocused = column_ == 1,
                                             .listEmpty = items[column_].empty(),
                                             .equippable = view_->equippable,
                                             .equipped = view_->equipped,
                                             .playerHasJunk = view_->playerHasJunk,
                                             .locked = locked,
                                             .lockable = view_->lockable,
                                             .sortField = sortField,
                                             .tab = static_cast<std::size_t>(tab_),
                                             .canTransferUnused = bulk && canTransferUnused_,
                                             .canTransferAid = bulk && canTransferAid_,
                                             .canStoreAll = bulk && storeAll_ > 0,
                                             .gamepad = gamepad,
                                             .otherListEmpty = items[1 - column_].empty(),
                                             .containerEmpty = table.entries[1].empty(),
                                             .containerName = containerName,
                                             .acceptKey = fusionui::fo4::AcceptKeyName()});
                // The mod's own C / LB turn the tabs here.
                const bool modPad = view_->modButton && !view_->modButton->label.empty();
                if (modPad)
                    specs.push_back({static_cast<std::uint32_t>(view_->offers ? FUSIONUI_PAD_START : FUSIONUI_PAD_X), "G", view_->modButton->label,
                                     view_->modButton->enabled, Action::ModButton});
                const auto lockKey = keybinds::KeyName("lockItemKey"), repairKey = keybinds::KeyName("transferRepairKey");
                // The pad button is the mod button's when no mod claims it.
                if (barter && view_->repairVendor && (!modPad || (!gamepad && lockKey != repairKey)))
                    specs.push_back({modPad ? keybinds::kNoPad : static_cast<std::uint32_t>(view_->offers ? FUSIONUI_PAD_START : FUSIONUI_PAD_X),
                                     lockKey != repairKey ? "B" : "", "", true, Action::Repair});
                // The player's keys; Lock, the mod button and Repair keep the menu's pad button unless the player set one.
                std::vector<std::string> keyNames(specs.size());
                for (std::size_t i = 0; i < specs.size(); ++i) {
                    auto& spec = specs[i];
                    const char* id = ActionKey(spec.action);
                    if (!id) continue;
                    if (!spec.key.empty()) spec.key = keyNames[i] = keybinds::KeyName(id);
                    const auto pad = keybinds::Pad(id);
                    const bool menuPad = spec.action == Action::Lock || spec.action == Action::ModButton || spec.action == Action::Repair;
                    if (!menuPad || (pad != keybinds::kNoPad && spec.action != Action::Lock)) spec.pad = pad;
                }
                std::vector<std::string> labels;
                labels.reserve(specs.size());
                for (const auto& spec : specs) labels.push_back(spec.action == Action::Repair ? view_->service.label : Label(spec.label));
                if (tools)
                    for (std::size_t i = 0; i < specs.size(); ++i)
                        if (specs[i].action == Action::Sort)
                            if (const auto sort = order_[column_].sort; sort != Sort::Game)
                                labels[i] = std::format("{} ({})", Label("$SORT"), lists::ColumnLabel(sort, lists.shared.names));
                std::vector<screens::Hint> hints;
                for (std::size_t i = 0; i < specs.size(); ++i) hints.push_back({specs[i].pad, specs[i].key.data(), labels[i].c_str(), specs[i].enabled});
                const auto enabled = TabsWithItems(view_->table->entries[0], view_->table->entries[1], barter);

                fo4::BeginMenu("##fusionhud-transfer", 0.0F, fo4::kFo76Stage);
                const auto corner = Label(barter ? "$VENDOR" : "$CONTAINER");
                const std::string currencyIcon = currency ? "" : "currency.caps";
                const auto amount = [&](const std::string& caps) { return currency && !caps.empty() ? std::format("{} {}", caps, *currency) : caps; };
                screens::TradeBalance balance;
                if (const auto& offer = view_->offer; view_->offers && offer.pending) {
                    const auto owed = std::to_string(std::abs(offer.owed));
                    balance = {.label = Label(offer.affordable ? BalanceKey(offer) : "$SecureTrade_NotEnoughCaps"),
                               .amount = offer.owed == 0 ? std::string{} : amount(offer.vendorShort ? std::format("{} / {}", view_->otherCaps, owed) : owed),
                               .currency = currencyIcon,
                               .arrow = offer.owed > 0 ? 1 : offer.owed < 0 ? -1 : 0,
                               .dim = !offer.affordable || offer.vendorShort};
                }
                screens::TradeView tradeView{.kind = barter ? screens::TradeKind::Barter : screens::TradeKind::Container,
                                             .tabs = view_->tabs,
                                             .tabEnabled = tabsEnabled_,
                                             .tab = tab_,
                                             // Off every stock hint: Z is the stock Sort. Barter's Invest is on View, so RB
                                             // is the next tab there too.
                                             .tabKeys = {keybinds::ImKey("transferPrevTabKey"), keybinds::ImKey("transferNextTabKey"),
                                                         keybinds::Pad("transferPrevTabKey"), keybinds::Pad("transferNextTabKey")},
                                             .player = {view_->playerTitles[static_cast<std::size_t>(tab_)], view_->playerWeight, amount(view_->playerCaps), currencyIcon},
                                             .other = {view_->notice.empty() ? view_->otherTitles[static_cast<std::size_t>(tab_)]
                                                                               : std::format("{} - {}", view_->otherTitles[static_cast<std::size_t>(tab_)], view_->notice),
                                                       view_->otherWeight, amount(view_->otherCaps), currencyIcon},
                                             .playerItems = items[0],
                                             .otherItems = items[1],
                                             .playerList = &lists_[0],
                                             .otherList = &lists_[1],
                                             .column = column_,
                                             .corner = corner,
                                             .hints = hints,
                                             // A std::string{} arm would make the view point at a temporary copy, gone before the draw.
                                             .status = balance.label.empty() ? std::string_view{view_->status} : std::string_view{},  // the balance takes its place
                                             .balance = balance,
                                             .interactive = !modal,
                                             .session = view_->session};
                const bool searchKey = tools && lists.search && !modal && !typing && keybinds::KeyPressed("listSearchKey");
                // Activate may be bound to F: the search chord must not also move the selected item.
                if (searchKey) nav.accept = false;
                const std::string shownFormat = fusionhud::i18n::Text("$FusionHUD_ShownWeight", "SHOWN WT {}");
                const std::string columnsFormat = fusionhud::i18n::Text("$FusionHUD_ColumnsPage", "Columns {}/{} >");
                const std::string searchHint = fusionhud::i18n::Text("$FusionHUD_SearchHint", "Search...");
                for (std::size_t side = 0; side < 2 && tools; ++side) {
                    auto& panel = side == 0 ? tradeView.player : tradeView.other;
                    panel.iconScale = lists.shared.iconScale;
                    if (lists.columns) {
                        panel.columnDividers = lists.shared.dividers;
                        const auto columns = PageColumns(pools_[side], page_[side], lists.shared.pageSize);
                        for (std::size_t c = 0; c < columns.size(); ++c) {
                            panel.headings.emplace_back(lists::ColumnLabel(columns[c], lists.shared.names));
                            if (columns[c] == order_[side].sort) panel.sortedHeading = static_cast<int>(c);
                        }
                        if (barter && order_[side].sort == Sort::Value) panel.sortedHeading = screens::kPriceHeading;
                        panel.descending = order_[side].descending;
                        if (const auto pages = ColumnPages(pools_[side], lists.shared.pageSize); pages > 1) {
                            const auto page = page_[side] + 1;
                            panel.pager = std::vformat(columnsFormat, std::make_format_args(page, pages));
                        }
                        if (lists.shared.shownWeight && shownWeight_[side]) {
                            const auto weight = Cell({.weight = *shownWeight_[side], .count = 1}, Sort::Weight);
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
                // A new selection's stats arrive a frame or more later: the last card stays up meanwhile, or only its header shows.
                const auto* activeCard = swapped ? &items[swapped->side][swapped->row] : view_->cardSide >= 0 && heldCard_ ? &*heldCard_ : nullptr;
                const auto result = screens::TradeMenu(tradeView, modal ? fo4::Nav{} : nav, activeCard, view_->cardThreshold);
                if (swapped) items[static_cast<std::size_t>(swapped->side)][swapped->row] = std::move(swapped->item);
                for (std::size_t side = 0; side < 2; ++side) {
                    const auto& list = side == 0 ? result.player : result.other;
                    if (queries[side] != query_[side]) Keep(static_cast<int>(side), shown);
                    if (list.pager) page_[side] = (page_[side] + 1) % ColumnPages(pools_[side], lists.shared.pageSize);
                    if (list.heading >= 0) {
                        const auto columns = PageColumns(pools_[side], page_[side], lists.shared.pageSize);
                        if (barter && list.heading == screens::kPriceHeading)
                            SetOrder(static_cast<int>(side), Click(order_[side], Sort::Value), pools_[side], shown);
                        else if (static_cast<std::size_t>(list.heading) < columns.size())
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
                        else if (!typing && !searchKey) {
                            for (const auto& spec : specs) {
                                // The mod says why when its greyed button is pressed.
                                if (!spec.enabled && spec.action != Action::ModButton) continue;
                                const char* id = ActionKey(spec.action);
                                if (spec.action == Action::Repair && ImGui::GetIO().KeyMods && !keybinds::Key(id).second) continue;
                                const bool keyed = id && !spec.key.empty();
                                const auto key = keyed ? keybinds::ImKey(id) : ImGuiKey_None;
                                const auto pad = id ? fusionui::client::KeyFromPad(spec.pad) : PadKey(spec.pad);
                                const bool padFired = pad == ImGuiKey_GamepadBack ? viewTap_ && ImGui::IsKeyReleased(pad)
                                                                                  : pad != ImGuiKey_None && ImGui::IsKeyPressed(pad, false);
                                const bool pressed = (keyed && keybinds::KeyPressed(id)) || padFired;
                                if (spec.action == Action::TakeAll) {
                                    // Take All closes the menu. Quick Loot's Transfer is the same button and acts as it comes up,
                                    // so closing on the press would let that release open the container again.
                                    if (pressed) takeAllDown_ = true;
                                    if (!ImGui::IsKeyReleased(key) && !ImGui::IsKeyReleased(pad)) continue;
                                    if (!std::exchange(takeAllDown_, false)) continue;
                                    act(spec.action);
                                    break;
                                }
                                if (pressed) {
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
                session_ = view_->session;
                tab_ = static_cast<int>(kInventoryTab);
                modal_ = Modal::None;
                lists_ = {};
                sentRevision_ = 0;
                // ContainerMenu opens on the container's list when it has anything.
                column_ = view_->table->entries[1].empty() ? 0 : 1;
                reported_ = {};
                order_ = view_->orders;
                query_ = {};
                keyringOpen_ = {};
                page_ = {};
                keep_ = {};
                heldCard_.reset();
                panelKeys_ = {};
                drawnPending_ = {};
                tabsFor_ = 0;
                takeAllDown_ = false;
            }

            void StoreAll() const {
                if (const auto& panel = panelKeys_[0])
                    Send({Command::Bulk, 0, 0, static_cast<int>(Action::StoreAll), static_cast<int>(panel->tab), panel->query});
            }

            void Keep(int side, const std::array<std::vector<std::size_t>, 2>& shown) {
                if (const auto at = Selected(side, shown)) keep_[side] = view_->table->entries[side][*at].index;
            }

            void SetOrder(int side, Order order, std::span<const Sort> pool, const std::array<std::vector<std::size_t>, 2>& shown) {
                Keep(side, shown);
                order_[side] = order;
                page_[side] = PageOf(pool, order.sort, page_[side], view_->lists.shared.pageSize);
                RememberOrder(static_cast<std::size_t>(side), order);
            }

            bool OnKeyring(int side, const std::array<std::vector<std::size_t>, 2>& shown) const {
                const int selected = lists_[side].Selected();
                return selected >= 0 && static_cast<std::size_t>(selected) < shown[side].size() && shown[side][static_cast<std::size_t>(selected)] == kKeyringRow;
            }

            std::string Label(std::string_view key) const {
                // A converted FNV mod's con_SetGameSetting texts (Nova Arizona's denarii vendors).
                if (view_->barter && (key == "$SecureTrade_NotEnoughCaps" || key == "$VendorCapsShort"))
                    if (auto text = fnvui::BarterText(key == "$VendorCapsShort" ? "sMerchantNoGold" : "sNotEnoughCaps")) return *text;
                for (const auto& [from, to] : view_->labels)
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

            std::string VendorShort() const {
                auto warning = Label("$VendorCapsShort");
                if (const auto at = warning.find("{1}"); at != std::string::npos) warning.replace(at, 3, std::to_string(view_->otherCapsValue));
                return warning;
            }

            std::string OfferWarning() const {
                return !view_->offer.affordable ? Label("$SecureTrade_NotEnoughCaps") : view_->offer.vendorShort ? VendorShort() : std::string{};
            }

            std::string DealWarning(const Deal& deal) const {
                return !deal.affordable ? Label("$SecureTrade_NotEnoughCaps") : deal.vendorShort ? VendorShort() : std::string{};
            }

            static void Send(const Request& request) {
                std::lock_guard lock(g_mutex);
                g_requests.push_back(request);
            }

            void Act(Action action, const std::array<std::vector<std::size_t>, 2>& shown) {
                const auto at = Selected(column_, shown);
                const Entry* entry = at ? &view_->table->entries[column_][*at] : nullptr;
                confirmSelected_ = 0;
                switch (action) {
                    case Action::Transfer: {
                        if (OnKeyring(column_, shown)) {
                            keyringOpen_[column_] = !keyringOpen_[column_];
                            return;
                        }
                        // Moving an item in or out of the offer renumbers the rows: wait for the new ones. A bulk run renumbers
                        // them too, under a pending quantity or confirm.
                        if (!entry || view_->bulkBusy || (view_->offers && sentRevision_ == view_->table->revision)) return;
                        const auto& io = ImGui::GetIO();
                        const auto press = OnPress(*entry, view_->barter, column_ == 0, view_->offers, HeldAmount(io.KeyShift, io.KeyCtrl));
                        if (!press.quantity && !press.confirm && press.count <= 0) return;
                        pending_ = {column_, entry->index, view_->table->rows[column_][*at].name, entry->value, press.confirm};
                        quantity_ = Quantity::Open(DisplayCount(*entry));
                        typed_ = {};
                        quantity_.value = press.quantity ? quantity_.value : std::max(press.count, 1);
                        if (press.quantity) modal_ = Modal::Quantity;
                        else if (press.confirm) AskPrice();
                        else Finish();
                        break;
                    }
                    case Action::TakeAll:
                        if (ConfirmsTakeAll(shown[1].size()) &&
                            !messagebox::quick::Skips(messagebox::quick::Prompt::TakeAll, view_->quick,
                                                      {.stealing = view_->mode == Mode::Steal || view_->mode == Mode::Pickpocket}))
                            modal_ = Modal::TakeAll;
                        else Send({Command::TakeAll});
                        break;
                    case Action::StoreAll:
                        // Unlike Take All, which follows FO4's item threshold, Store All always asks unless Quick Confirm is on.
                        if (!messagebox::quick::Skips(messagebox::quick::Prompt::TakeAll, view_->quick))
                            modal_ = Modal::StoreAll;
                        else StoreAll();
                        break;
                    case Action::Lock:
                        if (entry && column_ == 0) Send({Command::Lock, 0, entry->index});
                        break;
                    case Action::EquipOrStore:
                        if (view_->mode == Mode::Teammate) {
                            if (entry) Send({Command::ToggleEquip, column_, entry->index});
                        } else Send({Command::YButton});
                        break;
                    case Action::Sort:
                        if (view_->lists.tools) SetOrder(column_, Next(order_[column_], sorts_[column_]), pools_[column_], shown);
                        else Send({Command::Sort, column_, 0, 0, static_cast<int>(kTabs[static_cast<std::size_t>(tab_)].engineTab)});
                        break;
                    case Action::Inspect:
                        if (entry) Send({Command::Inspect, column_, entry->index});
                        break;
                    case Action::Repair:
                    case Action::Exit:
                        // An offer still being renumbered would be lost by the switch; leaving is never held up.
                        if (action == Action::Repair && view_->offers && sentRevision_ == view_->table->revision) break;
                        switchOnLeave_ = action == Action::Repair;
                        if (view_->offers && view_->offer.pending) modal_ = Modal::Leave;
                        else Send({switchOnLeave_ ? Command::Repair : Command::Exit});
                        break;
                    case Action::AcceptTrade:
                        // A short vendor keeps its box: the warning says the player gives value away.
                        if (QuickTrade() && view_->offer.Acceptable() && !view_->offer.vendorShort) Send({Command::AcceptTrade});
                        else modal_ = Modal::Accept;
                        break;
                    case Action::ResetTrade: modal_ = Modal::Reset; break;
                    case Action::TransferUnused:
                    case Action::TransferAid: Send({Command::Bulk, 0, 0, static_cast<int>(action)}); break;
                    case Action::ToPlayer: column_ = 0; break;
                    case Action::ToContainer: column_ = 1; break;
                    case Action::Invest: Send({Command::Invest}); break;
                    case Action::ModButton:
                        // The hidden movie's own selection may have spoken last.
                        if (entry) Send({Command::Focus, column_, entry->index, 1});
                        Send({Command::ModButton});
                        break;
                    case Action::None: break;
                }
            }

            // Per-item modals: a stack picks its count first; a barter then confirms the price, and only OK moves
            // the item (transferItem, then the offer is accepted at once).
            void DrawModal(const fo4::Nav& nav) {
                const std::string accept = Label("$ACCEPT"), cancel = Label("$CANCEL");
                if (modal_ == Modal::TakeAll || modal_ == Modal::StoreAll) {
                    const bool take = modal_ == Modal::TakeAll;
                    const auto header = Label(take ? "$Container_ConfirmTakeAll" : "$ConfirmStoreAll"), ok = Label("$OK");
                    const std::array<const char*, 2> buttons{ok.c_str(), cancel.c_str()};
                    const int chosen = screens::Confirm({.header = header, .buttons = buttons}, confirmSelected_, nav);
                    if (chosen == 0 && take) Send({Command::TakeAll});
                    else if (chosen == 0) StoreAll();
                    if (chosen >= 0) modal_ = Modal::None;
                    return;
                }
                const std::string_view currency = fnvui::BarterText("sInventoryCaps") ? "" : "currency.caps";
                if (modal_ == Modal::Accept || modal_ == Modal::Reset || modal_ == Modal::Leave) {
                    const bool accepting = modal_ == Modal::Accept;
                    const auto& offer = view_->offer;
                    const auto header = Label(accepting ? "$ConfirmTrade" : "$CancelTradeInProgress"), ok = Label("$OK");
                    const auto balance = accepting ? Label(BalanceKey(offer)) : std::string{};
                    const auto value = accepting && offer.owed != 0 ? std::to_string(std::abs(offer.owed)) : std::string{};
                    const auto warning = accepting ? OfferWarning() : std::string{};
                    const std::array<const char*, 2> buttons{ok.c_str(), cancel.c_str()};
                    const int chosen = screens::Confirm({.header = header, .item = balance, .value = value, .currency = currency, .warning = warning,
                                                         .buttons = buttons, .disabled = accepting && !offer.Acceptable() ? 0 : -1},
                                                        confirmSelected_, nav);
                    if (chosen == 0) {
                        Send({accepting ? Command::AcceptTrade : Command::ResetTrade});
                        if (modal_ == Modal::Leave) Send({switchOnLeave_ ? Command::Repair : Command::Exit});
                    }
                    if (chosen >= 0) modal_ = Modal::None;
                    return;
                }
                if (modal_ == Modal::Quantity) {
                    const auto header = Label("$SETQUANTITY"), max = fusionhud::i18n::Text("$FusionHUD_Max", "MAX");
                    const int maxValue = pending_.confirm ? MaxQuantity(pending_.unitPrice, quantity_.maximum, pending_.side == 1, view_->playerCapsValue,
                                                                        view_->otherCapsValue)
                                                          : 0;
                    const int before = quantity_.value;
                    for (int digit = 0; digit < 10; ++digit)
                        if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_0 + digit), false) ||
                            ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_Keypad0 + digit), false))
                            typed_.Key(quantity_, digit);
                    if (ImGui::IsKeyPressed(ImGuiKey_Backspace)) typed_.Key(quantity_, -1);
                    const auto deal = MakeDeal(pending_.unitPrice, quantity_.value, pending_.side == 1, view_->playerCapsValue, view_->otherCapsValue);
                    const auto total = pending_.confirm ? std::to_string(deal.total) : std::string{};
                    const auto warning = pending_.confirm ? DealWarning(deal) : std::string{};
                    const auto q = screens::Quantity({.header = header, .accept = accept.c_str(), .cancel = cancel.c_str(), .max = max.c_str(), .maxValue = maxValue},
                                                     quantity_, nav, {.value = total, .currency = currency, .warning = warning});
                    if (quantity_.value != before) Send({Command::Quantity, pending_.side, pending_.index, quantity_.value});
                    if (q.choice == 0) {
                        if (pending_.confirm) AskPrice();
                        else Finish();
                    } else if (q.choice == 1) {
                        Close();
                    }
                    return;
                }
                const bool buying = pending_.side == 1;
                const auto deal = MakeDeal(pending_.unitPrice, quantity_.value, buying, view_->playerCapsValue, view_->otherCapsValue);
                const auto name = quantity_.value > 1 ? std::format("{} ({})", pending_.name, quantity_.value) : pending_.name;
                const auto warning = DealWarning(deal);
                const auto header = Label(buying ? "$CONFIRMPURCHASE" : "$CONFIRMSALE");
                const auto ok = Label("$OK");
                const std::array<const char*, 2> buttons{ok.c_str(), cancel.c_str()};
                const int chosen = screens::Confirm({.header = header,
                                                     .item = name,
                                                     .value = std::to_string(deal.total),
                                                     .currency = currency,
                                                     .warning = warning,
                                                     .buttons = buttons,
                                                     .disabled = deal.affordable ? -1 : 0},
                                                    confirmSelected_, nav);
                if (chosen == 0) Finish();
                else if (chosen == 1) Close();
            }

            bool QuickTrade() const { return messagebox::quick::Skips(messagebox::quick::Prompt::Trade, view_->quick); }

            // The price confirm after a pick; [MessageBoxes] bQuickConfirm skips it unless it would warn.
            void AskPrice() {
                const auto deal = MakeDeal(pending_.unitPrice, quantity_.value, pending_.side == 1, view_->playerCapsValue, view_->otherCapsValue);
                if (QuickTrade() && deal.affordable && !deal.vendorShort) Finish();
                else modal_ = Modal::Confirm;
            }

            void Finish() {
                Send({Command::Transfer, pending_.side, pending_.index, quantity_.value});
                if (view_->barter && !view_->offers) Send({Command::Complete});
                sentRevision_ = view_->table->revision;
                Close();
            }

            void Close() {
                Send({Command::Quantity, pending_.side, pending_.index, -1});
                modal_ = Modal::None;
            }

            // Engine objects stay on the game side; the renderer publishes only selection and geometry.
            void Report(const std::array<std::vector<std::size_t>, 2>& shown, std::optional<screens::PreviewSlot> slot) {
                const auto at = Selected(column_, shown);
                Selection now;
                if (at) now = {column_, view_->table->entries[column_][*at].index};
                // The hidden movie reports its own selection after a list rebuild, and the mod's button follows the last one.
                const bool rebuilt = view_->modButton && reportedRows_ != view_->table->revision;
                const bool moved = now != reported_, changed = moved || rebuilt;
                reported_ = now;
                reportedRows_ = view_->table->revision;
                std::lock_guard lock(g_mutex);
                g_previewRequest = {view_->session, now, slot};
                g_selection = now;
                g_drawnPending = drawnPending_;
                if (changed && now.side >= 0) g_requests.push_back({Command::Focus, now.side, now.index, !moved || Clock::now() < quietFocus_ ? 1 : 0});
            }

            std::shared_ptr<const Snapshot> view_;
            std::uint64_t session_{~0ull};
            std::uint64_t sentRevision_{};
            std::array<screens::ListModel, 2> lists_;
            int column_{1};
            int tab_{};
            bool viewTap_{};  // View went down in this window and no jump used it
            bool takeAllDown_{};  // Take All's button went down in this window
            Selection reported_{};
            std::uint64_t reportedRows_{};
            Clock::time_point quietFocus_{};
            std::array<Order, 2> order_{};
            std::array<std::string, 2> query_;
            std::array<bool, 2> keyringOpen_{};
            std::array<std::size_t, 2> page_{};
            std::array<std::optional<std::uint32_t>, 2> keep_;
            std::optional<screens::Item> heldCard_;
            std::array<std::vector<Sort>, 2> pools_, sorts_;  // the columns shown, the sort cycle
            std::array<std::optional<PanelKey>, 2> panelKeys_;
            std::array<std::vector<std::size_t>, 2> shown_;
            std::array<std::vector<screens::Item>, 2> items_;
            std::array<std::vector<bool>, 2> waiting_;
            std::array<std::optional<double>, 2> shownWeight_;
            std::array<std::vector<std::uint32_t>, 2> drawnPending_;
            std::uint64_t tabsFor_{};
            std::array<bool, kTabs.size()> tabsEnabled_{};
            bool canTransferUnused_{}, canTransferAid_{};
            std::size_t storeAll_{};  // player rows Store All would move
            struct Pending {
                int side{};
                std::uint32_t index{};
                std::string name;
                int unitPrice{-1};
                bool confirm{};
            } pending_;
            bool switchOnLeave_{};
            enum class Modal { None, Quantity, Confirm, TakeAll, StoreAll, Accept, Reset, Leave } modal_{Modal::None};
            Quantity quantity_;
            TypedQuantity typed_;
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
            g_state.repairTarget = {};
            g_state.menu = menu;
            g_state.session = ++sessions;
            g_state.leased = false;
            g_state.code = Value();
            g_state.failed = false;
            g_state.dirty = true;
            g_state.listRewritten = false;
            g_state.rowOptions = {};
            g_state.sizes = {};
            g_state.iconsAsked = {};
            g_state.iconRevision = 0;
            g_state.card = {};
            g_state.snapshot = {};
            g_state.bulk.reset();
            g_state.opener = {};
            std::lock_guard lock(g_mutex);
            g_requests.clear();
            g_selection = {};
            g_previewRequest = {};
            g_drawnPending = {};
        }

        // Asked again when a render finishes, in case a full queue dropped one.
        void RequestDrawnIcons(RE::ContainerMenuBase& menu) {
            std::array<std::vector<std::uint32_t>, 2> drawn;
            {
                std::lock_guard lock(g_mutex);
                drawn = g_drawnPending;
            }
            const auto revision = itemicons::Revision();
            if (drawn == g_state.iconsAsked && revision == g_state.iconRevision) return;
            g_state.iconsAsked = drawn;
            g_state.iconRevision = revision;
            for (std::uint32_t side = 0; side < 2; ++side)
                for (const auto index : drawn[side])
                    if (const auto stack = StackOf(menu, side == 1, index); stack.item && stack.stack)
                        itemicons::Key(*stack.item->object, stack.stack->extra.get());
        }

        void UpdatePreview(RE::ContainerMenuBase& menu) {
            if (itemicons::Rendering()) {
                ClosePreview();
                return;
            }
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
            if (ListsPending(menu)) return;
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
            const auto place = PlacePreview(slot, *object);
            const auto size = std::min(place.size, pull::ItemRowOf(subject).previewSize.value_or(place.size));
            g_preview.Show(object, g_previewExtra.get(), place.x, place.y, kRenderer, RE::UI_DEPTH_PRIORITY::kStandard3DModel, size);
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
                // The engine's Take All takes nothing from a list that waits for its update, and still closes the menu.
                if (request.command == Command::TakeAll && menu.containerInv.entriesInvalid) {
                    std::lock_guard lock(g_mutex);
                    g_requests.push_back(request);
                    continue;
                }
                Run(menu, barter, request);
                if (ChangesRows(request.command)) g_state.dirty = true;
                else g_state.panelsDirty = true;
            }
            Lease(menu);
            WrapShow3D(menu);
            itemicons::Tick();
            if (g_state.bulk && g_state.code.IsObject()) StepBulk(menu, g_state.code);
            // The mod sets its button a moment after the selection or a repair.
            if (barter && ReadModButton(menu.menuObj) != g_state.snapshot.modButton) g_state.panelsDirty = true;
            Build(menu, barter);
            RequestDrawnIcons(menu);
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
            const auto target = g_state.repairTarget;
            const auto owner = g_state.snapshot.service.owner;
            ResetState(nullptr);
            if (target) F4SE::GetTaskInterface()->AddTask([target, owner] {
                const auto vendor = target.get();
                vendors::Open(vendor.get(), owner);
            });
        }

        using InventoryRows = void (*)(RE::ContainerMenuBase*, RE::InventoryUserUIInterface&, RE::BSTArray<const RE::TESBoundObject*>&, Value&,
                                       void*, bool);
        InventoryRows g_inventoryRows{};
        REL::Relocation<void (*)(RE::BarterMenu*, std::uint32_t, std::uint32_t, bool)> g_transferBarterItem;
        thread_local RE::BarterMenu* g_activeBarterTransfer{};

        void UpdateInventoryRows(RE::ContainerMenuBase* menu, RE::InventoryUserUIInterface& inventory, RE::BSTArray<const RE::TESBoundObject*>& partial,
                                 Value& rows, void* validation, bool inContainer) {
            if (menu == g_state.menu) {
                g_state.listRewritten = true;
                if (g_state.bulk) g_state.dirty = true;  // the next bulk step waits for these rows
            }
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

    screens::PreviewSlot PlacePreview(screens::PreviewSlot slot, const RE::TESBoundObject& object) {
        const auto* graphics = RE::BSGraphics::State::GetSingleton();
        if (!graphics || !graphics->backBufferHeight || !settings::Effective()->GetBool("Transfer", "bLargePreview", true)) return slot;
        const auto* weapon = object.As<RE::TESObjectWEAP>();
        const bool thrown = weapon && (weapon->weaponData.type == RE::WEAPON_TYPE::kGrenade || weapon->weaponData.type == RE::WEAPON_TYPE::kMine);
        return LargePreview(slot, static_cast<float>(graphics->backBufferWidth) / static_cast<float>(graphics->backBufferHeight),
                            weapon && !thrown);
    }

    void Install() {
        if (!RE::UI::GetSingleton()) return;
        fusionui::Register(Window(), {.name = "FusionHUDTransfer", .modal = true, .pausesGame = false});
        g_rowsHooked = fusionframework::hooks::Install({ids::Barter::UpdateInventoryRows, reinterpret_cast<void*>(&UpdateInventoryRows),
                                                        reinterpret_cast<void**>(&g_inventoryRows)},
                                                       "transfer");
        if (g_rowsHooked) {
            REL::Relocation<std::uintptr_t> table{RE::BarterMenu::VTABLE[0]};
            ArmAndWrite(table, 0x15, g_transferBarterItem, TransferBarterItem);
        }
        Hooks<RE::ContainerMenu>::Install();
        Hooks<RE::BarterMenu>::Install();
        RE::UI::GetSingleton()->RegisterSink<RE::MenuOpenCloseEvent>(&g_pauseWatch);
        spdlog::info("transfer: hooked to ContainerMenu and BarterMenu ([Transfer] bEnabled)");
    }
}

namespace fusionhud::keybinds {
    void RegisterTradeKeys() {
        using i18n::Text;
        const std::vector<std::string> containers{"Containers"}, barter{"Barter"}, both{"Containers", "Barter"}, exchange{"Exchange"},
            repair{"Repair"};
        const auto transferWhen = Text("$FusionHUD_KeyTransferWhen", "The container and barter menus.");
        Add({"transferTakeAllKey", Text("$FusionHUD_KeyTakeAll", "Take All"), 'R', 0, FUSIONUI_PAD_X, containers, transferWhen});
        Add({"transferStoreAllKey", Text("$FusionHUD_KeyStoreAll", "Store All"), 'Q', 0, FUSIONUI_PAD_START, containers, transferWhen});
        Add({"transferEquipKey", Text("$FusionHUD_KeyEquipOrStore", "Equip / Store All Junk / Transfer Unused or Aid"), 'T', 0, FUSIONUI_PAD_Y, containers,
             transferWhen});
        Add({"transferInspectKey", Text("$FusionHUD_KeyTransferInspect", "Inspect Item"), 'X', 0, FUSIONUI_PAD_RS, both, transferWhen});
        Add({"transferSortKey", Text("$FusionHUD_KeyTransferSort", "Sort"), 'Z', 0, FUSIONUI_PAD_LS, both, transferWhen});
        Add({"transferPrevTabKey", Text("$FusionHUD_KeyPreviousTab", "Previous Tab"), 'C', 0, FUSIONUI_PAD_LB, both, transferWhen});
        Add({"transferNextTabKey", Text("$FusionHUD_KeyNextTab", "Next Tab"), 'V', 0, FUSIONUI_PAD_RB, both, transferWhen});
        Add({"transferModKey", Text("$FusionHUD_KeyModButton", "Mod Button"), 'G', 0, kNoPad, both,
             Text("$FusionHUD_KeyModButtonWhen", "A mod adds its own button to the container or barter menu. The controller uses the menu's free button unless you set one.")});
        Add({"transferRepairKey", Text("$FusionHUD_KeyVendorRepair", "Vendor Repair"), 'B', 0, kNoPad, barter,
             Text("$FusionHUD_KeyVendorRepairWhen", "Bartering with a vendor who repairs. The controller uses the menu's free button unless you set one.")});
        Add({"tradeAcceptKey", Text("$FusionHUD_KeyAcceptTrade", "Accept Trade"), 'R', 0, FUSIONUI_PAD_X, barter,
             Text("$FusionHUD_KeyTradeOfferWhen", "Bartering, with trade offers on.")});
        Add({"tradeResetKey", Text("$FusionHUD_KeyResetTrade", "Reset Trade"), 'T', 0, FUSIONUI_PAD_Y, barter,
             Text("$FusionHUD_KeyTradeOfferWhen", "Bartering, with trade offers on.")});
        Add({"tradeInvestKey", Text("$FusionHUD_KeyInvest", "Invest"), 'Q', 0, FUSIONUI_PAD_BACK, barter,
             Text("$FusionHUD_KeyInvestWhen", "Bartering, with the Cap Collector perk.")});

        const auto exchangeWhen = Text("$FusionHUD_KeyExchangeWhen", "A mod's exchange menu.");
        Add({"exchangeAcceptKey", Text("$FusionHUD_KeyExchangeAccept", "Accept Exchange"), 'R', 0, FUSIONUI_PAD_X, exchange, exchangeWhen});
        Add({"exchangeClearKey", Text("$FusionHUD_KeyExchangeClear", "Clear Exchange"), 'T', 0, FUSIONUI_PAD_Y, exchange, exchangeWhen});
        Add({"exchangeAllKey", Text("$FusionHUD_KeyExchangeAll", "Move All"), VK_SPACE, 0, FUSIONUI_PAD_RS, exchange, exchangeWhen});
        Add({"exchangeSortKey", Text("$FusionHUD_KeyExchangeSort", "Sort Exchange"), 'Q', 0, FUSIONUI_PAD_BACK, exchange, exchangeWhen});
        Add({"exchangePrevTabKey", Text("$FusionHUD_KeyExchangePreviousTab", "Exchange Previous Tab"), 'Z', 0, FUSIONUI_PAD_LB, exchange, exchangeWhen});
        Add({"exchangeNextTabKey", Text("$FusionHUD_KeyExchangeNextTab", "Exchange Next Tab"), 'C', 0, FUSIONUI_PAD_RB, exchange, exchangeWhen});

        const auto repairWhen = Text("$FusionHUD_KeyRepairMenuWhen", "The repair menu.");
        Add({"repairKitKey", Text("$FusionHUD_KeyRepairKit", "Use Repair Kit"), 'T', 0, FUSIONUI_PAD_Y, repair,
             Text("$FusionHUD_KeyRepairKitWhen", "Repairing an item, with a repair kit.")});
        Add({"repairAllKey", Text("$FusionHUD_KeyRepairAll", "Repair All / Reset"), 'T', 0, FUSIONUI_PAD_Y, repair, repairWhen});
        Add({"repairDamagedOnlyKey", Text("$FusionHUD_KeyRepairDamagedOnly", "Only Damaged / Show All"), 'Q', 0, FUSIONUI_PAD_RS, repair, repairWhen});
        Add({"repairAcceptKey", Text("$FusionHUD_KeyRepairAccept", "Accept Repairs"), 'R', 0, FUSIONUI_PAD_X, repair,
             Text("$FusionHUD_KeyRepairAcceptWhen", "A vendor's repair menu while bartering.")});
        Add({"repairSortKey", Text("$FusionHUD_KeyRepairSort", "Sort Repairs"), 'X', 0, FUSIONUI_PAD_RT, repair,
             Text("$FusionHUD_KeyRepairSortWhen", "A vendor's repair menu, in every style but Fallout 76's.")});
        Add({"repairSortFo76Key", Text("$FusionHUD_KeyRepairSortFo76", "Sort Repairs (Fallout 76 Style)"), 'Z', 0, FUSIONUI_PAD_RT, repair,
             Text("$FusionHUD_KeyRepairSortFo76When", "A vendor's repair menu in a Fallout 76 style.")});
        Add({"repairTradeKey", Text("$FusionHUD_KeyRepairTrade", "Switch to Trade"), 'B', 0, FUSIONUI_PAD_START, repair,
             Text("$FusionHUD_KeyRepairTradeWhen", "A vendor's repair menu that can switch to bartering. The lock key wins when both are one key.")});
    }
}
