#include "pch.h"
#include "fusionui/Common.h"
#include "fusionui/screens/ConditionCards.h"
#include "repair/Repair.h"
#include <RE/U/UIUtils.h>
#include "fusionui/screens/InventoryModals.h"
#include "styles/common/Inventory.h"
#include "styles/fo76/Inventory.h"
#include "inspect/core/Card.h"
#include "inspect/Workbenches.h"
#include "lists/Lists.h"
#include "lists/Parts.h"
#include <fusionframework/Condition.h>
#include "lists/ItemSorter.h"
#include "hud/ItemIcons.h"
#include "hud/ItemTint.h"
#include "hud/Style.h"
#include "core/HoverCardRules.h"
#include "transfer/core/TransferRules.h"
#include <fusionframework/Translations.h>
#include <RE/T/TESObjectARMO.h>
#include <charconv>
#include <RE/B/BGSInventoryItemUtils.h>
#include "fusionframework/ModelPreview.h"
#include <atomic>
#include "repair/core/RepairRules.h"
#include "fusionhud/Codec.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "fusionui/fo4/MenuRefs.h"
#include "fusionui/fo4/Style.h"
#include "hud/Client.h"
#include "hud/Keybinds.h"
#include "hud/Providers.h"
#include "hud/Settings.h"
#include "hud/UiText.h"
#include "legends/ChoiceView.h"
#include "messagebox/core/MessageBox.h"

#include <algorithm>
#include <array>
#include <mutex>

namespace fusionhud::repair {
    namespace {
        // What the window shows; written on the main thread, copied by the render thread each frame.
        struct Shared {
            std::uint64_t session{};
            std::string owner;
            Frame frame;
            bool open{};
            bool panel{};  // [Workbench] bConfirmPanel: a confirm frame draws as the confirm panel
        };
        std::mutex g_mutex;
        Shared g_shared;

        struct PreviewItem {
            RE::TESBoundObject* object{};
            RE::BSTSmartPointer<RE::ExtraDataList> extra;
            std::uint32_t index{};
        };
        std::vector<PreviewItem> g_items;
        fusionframework::ModelPreview g_model;
        std::atomic_bool g_pending{};

        void ClearModels() {
            if (!g_items.empty()) g_model.Close();
            g_items.clear();
        }

        void Preview(std::uint64_t session, std::uint64_t revision, int index, const legends::view::Input& input) {
            auto* tasks = F4SE::GetTaskInterface();
            if (!tasks || (index >= 0 && input.modelSize <= 0) || g_pending.exchange(true)) return;
            tasks->AddTask([session, revision, index, input] {
                g_pending = false;
                {
                    std::lock_guard lock(g_mutex);
                    if (!g_shared.open || session != g_shared.session || revision != g_shared.frame.revision) return;
                }
                if (index < 0 || static_cast<std::size_t>(index) >= g_items.size()) {
                    g_model.Hide();
                    return;
                }
                const auto& item = g_items[static_cast<std::size_t>(index)];
                if (!item.object || !fusionui::Available()) {
                    g_model.Hide();
                    return;
                }
                g_model.Show(item.object, item.extra.get(), input.modelX, input.modelY, "FusionHUDServicePreview",
                             RE::UI_DEPTH_PRIORITY::kStandard3DModel, input.modelSize);
                g_model.Display();
            });
        }

        // The provider hears the action on the main thread, outside the lock.
        void Send(std::string owner, std::uint64_t revision, std::string action, std::uint32_t row) {
            F4SE::GetTaskInterface()->AddTask([owner = std::move(owner), revision, action = std::move(action), row] {
                for (const auto& entry : providers::Snapshot())
                    if (entry.name == owner && FUSIONHUD_HAS(FUSIONHUD_Provider, &entry.provider, repairAction) && entry.provider.repairAction) {
                        providers::Call<&FUSIONHUD_Provider::repairAction>(entry, "repairAction", revision, action.c_str(), row);
                        return;
                    }
            });
        }

        void ServiceAction(std::string owner, std::uint64_t revision, std::vector<std::size_t> rows, bool toggleLock) {
            F4SE::GetTaskInterface()->AddTask([owner, revision, rows = std::move(rows), toggleLock] {
                {
                    std::lock_guard guard(g_mutex);
                    if (!g_shared.open || g_shared.frame.revision != revision || g_shared.owner != owner) return;
                }
                auto* player = RE::PlayerCharacter::GetSingleton();
                if (!player || rows.empty()) return;
                std::vector<std::uint32_t> indices;
                indices.reserve(rows.size());
                for (auto index : rows) {
                    if (index >= g_items.size()) return;
                    auto& item = g_items[index];
                    auto current = fusionframework::condition::SelectEquipment(*player, item.object, item.index);
                    if (!current || current->stack->extra.get() != item.extra.get()) {
                        Send(owner, revision, "refresh", 0);
                        return;
                    }
                    if (toggleLock) {
                        itemlocks::ToggleStack(*player, item.object, item.index);
                        Send(owner, revision, "refresh", 0);
                        return;
                    }
                    if (itemlocks::Locked(item.object, item.extra.get())) {
                        Send(owner, revision, "refresh", 0);
                        return;
                    }
                    if (!indices.empty() && index <= indices.back()) return;
                    indices.push_back(static_cast<std::uint32_t>(index));
                }
                for (const auto& entry : providers::Snapshot())
                    if (entry.name == owner && FUSIONHUD_HAS(FUSIONHUD_Provider, &entry.provider, repairAction) && entry.provider.repairAction) {
                        if (entry.provider.repairCheckout) {
                            providers::Call<&FUSIONHUD_Provider::repairCheckout>(entry, "repairCheckout", revision,
                                indices.data(), static_cast<std::uint32_t>(indices.size()));
                            return;
                        }
                        std::string action = "pay";
                        for (auto index : indices) action += "," + std::to_string(index);
                        providers::Call<&FUSIONHUD_Provider::repairAction>(entry, "repairAction", revision, action.c_str(), 0u);
                        return;
                    }
            });
        }

        class Window final : public Client {
        public:
            void OnContextCreated(const fusionui::FrameContext& frame) override {
                fusionui::fo4::InitContext();
                fusionui::icons::Load(frame.d3d);
            }

            void Draw(const fusionui::FrameContext& frame) override {
                fusionui::icons::Load(frame.d3d);
                std::string owner;
                bool panel{};
                {
                    std::lock_guard lock(g_mutex);
                    if (!g_shared.open) return;
                    if (g_shared.session != session_) {
                        session_ = g_shared.session;
                        selected_ = 0;
                        serviceList_ = {};
                        age_ = 0;
                    }
                    owner = g_shared.owner;
                    frame_ = g_shared.frame;
                    panel = g_shared.panel;
                }
                age_ += frame.deltaSeconds;
                const bool armed = age_ >= messagebox::kArmSeconds;
                const auto kit = KitHint(frame_);
                if (frame_.confirm && panel) return DrawConfirm(owner, kit, armed);

                const int count = static_cast<int>(frame_.rows.size());
                selected_ = count ? std::clamp(selected_, 0, count - 1) : 0;
                if (frame_.service && frame_.checkout) return DrawVendor(owner, armed);
                legends::view::Screen screen{.title = frame_.title, .status = Status(frame_, count ? selected_ : -1), .description = frame_.help};
                for (const auto& row : frame_.rows)
                    screen.rows.push_back({.label = row.name, .value = Value(row), .dim = !row.repairable,
                                           .bar = BarFill(row.condition),
                                           .conditionThreshold = row.condition > 1 ? 0.0F : frame_.conditionThreshold});
                const auto repair = fusionhud::i18n::Text("$FusionHUD_Repair", "Repair"), done = fusionhud::i18n::Text("$FusionHUD_Done", "Done");
                const auto kitKey = keybinds::KeyName("repairKitKey");
                const std::array<fusionui::fo4::Hint, 3> hints{{
                    {FUSIONUI_PAD_A, "Enter", repair.c_str(), CanRepair(frame_, selected_)},
                    {FUSIONUI_PAD_B, "Tab", done.c_str()},
                    {keybinds::Pad("repairKitKey"), kitKey.c_str(), frame_.service ? frame_.repairAllLabel.c_str() : kit.c_str(), !frame_.service},
                }};
                fusionui::fo4::BeginMenu("##fusionhud-repair", 0.0F, fusionui::fo4::kFo76Stage);
                const auto input = frame_.service ?
                    legends::view::DrawService(frame_, serviceList_, selected_, std::span(hints.data(), frame_.repairAllLabel.empty() ? 2 : 3),
                                               lists::Settings(), armed) :
                    legends::view::DrawChoice(screen, selected_, std::span(hints.data(), kit.empty() ? 2 : 3), armed);
                fusionui::fo4::EndMenu();
                if (frame_.service) Preview(session_, frame_.revision, selected_, input);
                if (input.cancel || input.hint == 1) Send(owner, frame_.revision, "close", 0);
                else if ((input.accept || input.hint == 0) && CanRepair(frame_, selected_))
                    Send(owner, frame_.revision, "repair", static_cast<std::uint32_t>(selected_));
                else if (!frame_.service && (input.hint == 2 || (!kit.empty() && armed && keybinds::ImPressed("repairKitKey"))))
                    Send(owner, frame_.revision, "kit", 0);
            }

        private:
            void DrawVendor(const std::string& owner, bool armed) {
                auto& state = serviceList_;
                const auto& rows = frame_.rows;
                if (state.revision != frame_.revision || state.pending.size() != rows.size()) {
                    state.pending.assign(rows.size(), false);
                    state.revision = frame_.revision;
                    state.confirmLeave = state.confirmAll = false;
                }
                std::int64_t caps{}, total{}, due{}, count{};
                std::from_chars(frame_.caps.data(), frame_.caps.data() + frame_.caps.size(), caps);
                const auto eligible = [&](int i) {
                    return i >= 0 && static_cast<std::size_t>(i) < rows.size() && !rows[i].item.locked &&
                           rows[i].repairable && !rows[i].item.disabled && rows[i].condition < rows[i].after && rows[i].item.value > 0;
                };
                std::vector<std::size_t> all, pending;
                for (std::size_t i = 0; i < rows.size(); ++i) {
                    if (!eligible(static_cast<int>(i))) continue;
                    all.push_back(i);
                    total += rows[i].item.value;
                    count += rows[i].item.count;
                    if (state.pending[i]) {
                        pending.push_back(i);
                        due += rows[i].item.value;
                    }
                }
                auto pattern = frame_.allPattern;
                const auto fill = [&](std::string_view key, auto value) {
                    if (const auto at = pattern.find(key); at != std::string::npos) pattern.replace(at, key.size(), std::to_string(value));
                };
                fill("{count}", count);
                fill("{cost}", total);
                const auto label = [](const char* key) {
                    return transfer::HintLabel(key, [](std::string_view k) { return fusionframework::translations::Translate(k); });
                };
                const auto repair = i18n::Text("$FusionHUD_Repair", "Repair");
                const auto leave = label("$EXIT"), reset = label("$RESET");
                const auto accept = label("$ACCEPT");
                const auto lockKey = keybinds::KeyName("lockItemKey");
                // The other styles' tab bar steps on Z and C.
                const bool fo76 = style::Family() == fusionui::modern::theme::Family::Fallout76;
                const char* sortId = fo76 ? "repairSortFo76Key" : "repairSortKey";
                const auto allKey = keybinds::KeyName("repairAllKey"), damagedKey = keybinds::KeyName("repairDamagedOnlyKey"),
                           acceptKey = keybinds::KeyName("repairAcceptKey"), sortKey = keybinds::KeyName(sortId),
                           tradeName = keybinds::KeyName("repairTradeKey");
                const auto valid = [&](int i) { return i >= 0 && static_cast<std::size_t>(i) < rows.size(); };
                const int old = state.source;
                const auto lockText = label(valid(old) && rows[old].item.locked ? "$UNLOCK" : "$LOCK");
                const bool staged = !pending.empty();
                const auto allowed = [&](int i) { return eligible(i) && (frame_.barter || rows[i].item.value <= caps); };
                std::vector<fusionui::fo4::Hint> hints{
                    {FUSIONUI_PAD_A, fusionui::fo4::AcceptKeyName(), repair.c_str(), allowed(old)},
                    {FUSIONUI_PAD_B, "TAB", leave.c_str()},
                    {keybinds::Pad("repairAllKey"), allKey.c_str(), staged ? reset.c_str() : pattern.c_str(), staged || (!all.empty() && (frame_.barter || total <= caps))},
                    {keybinds::Pad("repairDamagedOnlyKey"), damagedKey.c_str(), state.damagedOnly ? frame_.showFull.c_str() : frame_.onlyDamaged.c_str()}};
                if (frame_.barter) hints.push_back({keybinds::Pad("repairAcceptKey"), acceptKey.c_str(), accept.c_str(), staged && due <= caps});
                const auto sortText = label("$SORT");
                const int sortHint = static_cast<int>(hints.size());
                hints.push_back({keybinds::Pad(sortId), sortKey.c_str(), sortText.c_str()});
                const int lockHint = static_cast<int>(hints.size());
                if (frame_.locks) hints.push_back({FUSIONUI_PAD_LS, lockKey.c_str(), lockText.c_str(), valid(old) && !staged});
                fusionui::fo4::BeginMenu("##fusionhud-repair", 0.0F, fusionui::fo4::kFo76Stage);
                const auto& trade = frame_.barterLabel;
                // The lock key wins when the player puts both on one key.
                const bool canTrade = !trade.empty(), tradeKey = !tradeName.empty() && lockKey != tradeName;
                const int tradeHint = static_cast<int>(hints.size());
                if (canTrade) hints.push_back({keybinds::Pad("repairTradeKey"), tradeKey ? tradeName.c_str() : "", trade.c_str()});
                const auto options = lists::Settings();
                for (auto& row : frame_.rows) {
                    if (!row.iconKey.empty()) row.item.iconRuns = itemicons::Find(row.iconKey).runs;
                    row.item.iconTint = itemtint::OfGlyph(row.iconKind);
                }
                const auto input = legends::view::DrawService(frame_, state, selected_, hints, options, armed && !state.confirmLeave && !state.confirmAll);
                if (staged) {
                    fusionui::styles::inventory::Balance(
                        {.label = label(due <= caps ? "$YOUPAY" : "$SecureTrade_NotEnoughCaps"),
                         .amount = std::to_string(due), .currency = frame_.currencyIcon, .arrow = 1, .dim = due > caps},
                        640, 614, fusionui::fo76::theme::Hud(fusionui::fo76::theme::Ink));
                }
                if (state.confirmLeave || state.confirmAll) {
                    const auto header = label(state.confirmAll ? "$ConfirmTrade" : "$CancelTradeInProgress"), ok = label("$OK"), cancel = label("$CANCEL");
                    const std::array<const char*, 2> buttons{ok.c_str(), cancel.c_str()};
                    const auto pay = state.confirmAll ? label("$YOUPAY") : std::string{};
                    const auto amount = state.confirmAll ? std::to_string(total) : std::string{};
                    const auto choice = fusionui::screens::Confirm({.header = header, .item = pay, .value = amount,
                        .currency = frame_.currencyIcon, .buttons = buttons},
                        state.confirmSelected, fusionui::fo4::ReadNav());
                    fusionui::fo4::EndMenu();
                    if (choice == 0 && state.confirmLeave) Send(owner, frame_.revision, state.switchOnLeave ? "barter" : "close", 0);
                    if (choice == 0 && state.confirmAll && total <= caps) ServiceAction(owner, frame_.revision, all, false);
                    if (choice >= 0) state.confirmLeave = state.confirmAll = false;
                    return;
                }
                fusionui::fo4::EndMenu();
                if (armed && valid(old) && valid(selected_) && old != selected_ && !ImGui::GetIO().WantTextInput)
                    F4SE::GetTaskInterface()->AddTask([] { RE::UIUtils::PlayMenuSound("UIMenuFocus"); });
                state.source = selected_;
                Preview(session_, frame_.revision, selected_, input);
                if (!armed || ImGui::GetIO().WantTextInput) return;
                const auto press = [&](int n, const char* id) { return input.hint == n || keybinds::ImPressed(id); };
                const bool switching = canTrade && (input.hint == tradeHint || keybinds::PadPressed("repairTradeKey") ||
                                                    (tradeKey && (keybinds::Key("repairTradeKey").second || !ImGui::GetIO().KeyMods) && keybinds::KeyPressed("repairTradeKey")));
                if (input.cancel || input.hint == 1 || switching) {
                    state.switchOnLeave = switching && !input.cancel;
                    if (!staged) Send(owner, frame_.revision, state.switchOnLeave ? "barter" : "close", 0);
                    else {
                        state.confirmLeave = true;
                        state.confirmSelected = 0;
                    }
                } else if (press(3, "repairDamagedOnlyKey")) state.damagedOnly = !state.damagedOnly;
                else if (press(sortHint, sortId)) state.cycleSort = true;
                else if (frame_.locks && !staged && valid(selected_) && (input.hint == lockHint || keybinds::KeyPressed("lockItemKey") || ImGui::IsKeyPressed(ImGuiKey_GamepadL3, false)))
                    ServiceAction(owner, frame_.revision, {static_cast<std::size_t>(selected_)}, true);
                else if (frame_.barter && press(4, "repairAcceptKey")) {
                    if (staged && due <= caps) ServiceAction(owner, frame_.revision, pending, false);
                } else if (press(2, "repairAllKey")) {
                    if (staged) state.pending.assign(rows.size(), false);
                    else if (frame_.barter) { for (auto i : all) state.pending[i] = true; }
                    else if (!all.empty() && total <= caps) {
                        state.confirmAll = true;
                        state.confirmSelected = 0;
                    }
                } else if ((input.accept || input.hint == 0 || ImGui::IsKeyPressed(fusionui::fo4::AcceptKey(), false)) && allowed(selected_)) {
                    if (frame_.barter) state.pending[selected_] = !state.pending[selected_];
                    else ServiceAction(owner, frame_.revision, {static_cast<std::size_t>(selected_)}, false);
                }
            }

            void DrawConfirm(const std::string& owner, const std::string& kit, bool armed) {
                const auto options = Options(frame_);
                const auto confirm = fusionhud::i18n::Text("$FusionHUD_Repair", "Repair"), cancel = fusionhud::i18n::Text("$FusionHUD_Cancel", "CANCEL");
                fusionui::fo4::BeginMenu("##fusionhud-repair", 0.0F, fusionui::fo4::kFo76Stage);
                const auto press = fusionui::screens::ConfirmPanel({.header = frame_.title, .before = frame_.before, .options = options,
                                                                    .notice = frame_.notice, .confirm = confirm.c_str(),
                                                                    .alt = frame_.alternateLabel.empty() ? nullptr : frame_.alternateLabel.c_str(),
                                                                    .alt2 = kit.empty() ? nullptr : kit.c_str(), .cancel = cancel.c_str()},
                                                                   selected_, fusionui::fo4::ReadNav(), frame_.conditionThreshold);
                fusionui::fo4::EndMenu();
                if (!armed) return;
                using Press = fusionui::screens::RepairPress;
                if (press == Press::Cancel) Send(owner, frame_.revision, "close", 0);
                else if (press == Press::Confirm && CanRepair(frame_, selected_)) Send(owner, frame_.revision, "repair", static_cast<std::uint32_t>(selected_));
                else if (press == Press::Alt && !frame_.alternateLabel.empty()) Send(owner, frame_.revision, "alternate", 0);
                else if (press == Press::Alt2) Send(owner, frame_.revision, "kit", 0);
            }

            std::uint64_t session_{};
            Frame frame_;
            ServiceList serviceList_;
            int selected_{};
            float age_{};
        };
        Window g_window;

        // Main thread: closes the window; `notify` tells the owner it went away without its repairHide.
        void CloseWindow(bool notify) {
            std::string owner;
            std::uint64_t revision{};
            {
                std::lock_guard lock(g_mutex);
                if (!g_shared.open) return;
                g_shared.open = false;
                owner = std::move(g_shared.owner);
                revision = g_shared.frame.revision;
                g_shared.owner.clear();
            }
            ClearModels();
            fusionui::Close(g_window);
            if (notify) Send(std::move(owner), revision, "closed", 0);
        }

        Frame Copy(const FUSIONHUD_RepairFrame& c) {
            Frame frame{.revision = c.revision, .title = codec::Text(c.title), .help = codec::Text(c.help), .notice = codec::Text(c.notice)};
            const bool confirm = FUSIONHUD_HAS(FUSIONHUD_RepairFrame, &c, ways);
            if (confirm) {
                frame.confirm = c.confirm != 0;
                if (frame.confirm && FUSIONHUD_HAS(FUSIONHUD_RepairFrame, &c, alternateLabel))
                    frame.alternateLabel = codec::Text(c.alternateLabel);
                frame.before = c.before;
                if (FUSIONHUD_HAS(FUSIONHUD_RepairFrame, &c, conditionThreshold)) frame.conditionThreshold = c.conditionThreshold;
                frame.kitCount = c.kitCount;
            }
            frame.service = !frame.confirm && FUSIONHUD_HAS(FUSIONHUD_RepairFrame, &c, offers) && codec::Readable(c.offers);
            if (frame.service && FUSIONHUD_HAS(FUSIONHUD_RepairFrame, &c, currencyIcon)) {
                frame.beforeLabel = codec::Text(c.beforeLabel);
                frame.afterLabel = codec::Text(c.afterLabel);
                frame.currencyIcon = codec::Text(c.currencyIcon);
                if (FUSIONHUD_HAS(FUSIONHUD_RepairFrame, &c, capsAmount)) {
                    frame.serviceLabel = codec::Text(c.serviceLabel);
                    frame.vendorName = codec::Text(c.vendorName);
                    frame.caps = codec::Text(c.capsAmount);
                }
                if (FUSIONHUD_HAS(FUSIONHUD_RepairFrame, &c, repairAllLabel)) {
                    frame.serviceSkill = codec::Text(c.serviceSkill);
                    frame.repairAllLabel = codec::Text(c.repairAllLabel);
                }
                if (FUSIONHUD_HAS(FUSIONHUD_RepairFrame, &c, allPattern) && c.allPattern) {
                    frame.checkout = true;
                    if (FUSIONHUD_HAS(FUSIONHUD_RepairFrame, &c, adjustmentPercent)) {
                        frame.adjustmentLabel = codec::Text(c.adjustmentLabel);
                        frame.adjustmentPercent = c.adjustmentPercent;
                    }
                    if (FUSIONHUD_HAS(FUSIONHUD_RepairFrame, &c, barterLabel)) frame.barterLabel = codec::Text(c.barterLabel);
                    if (frame.currencyIcon.empty() || frame.currencyIcon == "currency.caps.hud") frame.currencyIcon = "currency.caps";
                    frame.barter = settings::Effective()->GetString("Transfer", "sTrade", "instant") == "barter";
                    frame.locks = itemlocks::Installed();
                    frame.onlyDamaged = codec::Text(c.onlyDamaged);
                    frame.showFull = codec::Text(c.showFull);
                    frame.allPattern = codec::Text(c.allPattern);
                }
                if (FUSIONHUD_HAS(FUSIONHUD_RepairFrame, &c, costLabel)) frame.costLabel = codec::Text(c.costLabel);
            }
            for (std::uint32_t i = 0; codec::Readable(c.rows) && i < c.rowCount; ++i) {
                const auto& row = codec::At(c.rows, i);
                if (!codec::Readable(&row)) continue;
                Row copy{.name = codec::Text(row.name), .condition = row.condition, .repairable = row.repairable != 0,
                         .value = FUSIONHUD_HAS(FUSIONHUD_RepairRow, &row, value) ? codec::Text(row.value) : std::string{}};
                if (const auto* way = confirm && codec::Readable(c.ways) ? &codec::At(c.ways, i) : nullptr; codec::Readable(way)) {
                    copy.after = way->after;
                    for (std::uint32_t k = 0; codec::Readable(way->costs) && k < way->costCount; ++k)
                        if (const auto& cost = codec::At(way->costs, k); codec::Readable(&cost))
                            copy.costs.push_back({.name = codec::Text(cost.name), .need = cost.need, .have = cost.have});
                }
                if (const auto* entry = frame.service ? &codec::At(c.offers, i) : nullptr; codec::Readable(entry)) {
                    const auto& offer = *entry;
                    copy.after = offer.after;
                    copy.threshold = offer.threshold;
                    copy.balance = codec::Text(offer.balance);
                    if (FUSIONHUD_HAS(FUSIONHUD_RepairOffer, &offer, price)) {
                        copy.price = codec::Text(offer.price);
                        for (std::uint32_t j = 0; j < offer.statCount && j < 7 && codec::Readable(offer.stats); ++j) {
                            const auto& stat = codec::At(offer.stats, j);
                            auto& field = copy.stats.emplace_back();
                            field.label = codec::Text(stat.label);
                            field.before = codec::Text(stat.before);
                            field.after = codec::Text(stat.after);
                            if (FUSIONHUD_HAS(FUSIONHUD_RepairStat, &stat, isValue)) {
                                field.isValue = stat.isValue != 0;
                                if (stat.resistanceType >= 101 && stat.resistanceType <= 106) {
                                    field.icon = inspect::DamageIcon(static_cast<int>(stat.resistanceType - 100), true);
                                    if (j == 0 && field.label.empty()) field.label = fusionhud::i18n::Text("$FusionHUD_CardDamage", "Damage");
                                } else if (stat.resistanceType >= 1 && stat.resistanceType <= 6) {
                                    field.icon = inspect::DamageIcon(static_cast<int>(stat.resistanceType), false);
                                    if (j == 0 && field.label.empty()) field.label = fusionhud::i18n::Text("$FusionHUD_DamageResist", "Damage Resist");
                                }
                            } else field.isValue = j == 1 && offer.statCount == 2;
                        }
                    }
                    if (FUSIONHUD_HAS(FUSIONHUD_RepairOffer, &offer, insufficient)) {
                        copy.effect = codec::Text(offer.effect);
                        copy.insufficient = offer.insufficient != 0;
                    }
                }
                frame.rows.push_back(std::move(copy));
            }
            return frame;
        }

        // These pause the game themselves, unless the player's mods keep it running in them.
        bool OverMenu() {
            namespace menurefs = fusionui::fo4::menurefs;
            return menurefs::IsOpen<RE::PipboyMenu>() || menurefs::IsOpen<RE::BarterMenu>() ||
                   std::ranges::any_of(inspect::workbenches::kMenuNames, [](std::string_view name) { return menurefs::IsOpen(name.data()); });
        }
    }

    void Show(const char* provider, const FUSIONHUD_RepairFrame* frame) {
        if (!provider || !*provider || !frame || !FUSIONHUD_HAS(FUSIONHUD_RepairFrame, frame, rows)) return;
        auto copy = Copy(*frame);
        ClearModels();
        if (copy.service) {
            if (auto* player = RE::PlayerCharacter::GetSingleton())
                copy.weight = transfer::WeightText(player->GetWeightInContainer(),
                    player->GetActorValue(*RE::ActorValue::GetSingleton()->carryWeight));
            constexpr std::array categories{transfer::kInventoryTab, transfer::kWeaponsTab, transfer::kArmorTab, transfer::kApparelTab};
            for (std::size_t j = 0; j < categories.size(); ++j)
                copy.tabs[j] = transfer::TabLabel(categories[j], [](std::string_view key) { return fusionframework::translations::Translate(key); });
            g_items.resize(copy.rows.size());
            for (std::size_t i = 0; i < g_items.size(); ++i) {
                const auto& offer = codec::At(frame->offers, i);
                if (!codec::Readable(&offer) || !FUSIONHUD_HAS(FUSIONHUD_RepairOffer, &offer, extra) || !offer.object ||
                    (copy.checkout && !FUSIONHUD_HAS(FUSIONHUD_RepairOffer, &offer, stackIndex))) {
                    copy.rows[i].item.disabled = true;
                    continue;
                }
                g_items[i].object = static_cast<RE::TESBoundObject*>(const_cast<void*>(offer.object));
                g_items[i].extra.reset(static_cast<RE::ExtraDataList*>(const_cast<void*>(offer.extra)));
                auto& row = copy.rows[i];
                auto* object = g_items[i].object;
                auto* extra = g_items[i].extra.get();
                if (copy.checkout && FUSIONHUD_HAS(FUSIONHUD_RepairOffer, &offer, stackIndex)) {
                    g_items[i].index = offer.stackIndex;
                    row.item.locked = itemlocks::Locked(object, extra);
                }
                row.numbers = lists::FormStats(*object, extra);
                row.category = 1;
                if (const auto* armor = object->As<RE::TESObjectARMO>()) row.category = armor->armorData.rating > 0 ? 2 : 3;
                if (FUSIONHUD_HAS(FUSIONHUD_RepairOffer, &offer, equipped)) {
                    row.item.count = std::max(1, static_cast<int>(offer.count));
                    row.item.equipped = offer.equipped != 0;
                }
                row.item.disabled = !row.repairable || row.condition >= row.after || row.price.empty();
                lists::SetCount(row.numbers, row.item.count);
                const auto sorted = itemsorter::Of(object, row.name);
                row.item.name = sorted.name;
                row.iconKind = itemsorter::GlyphOf(object, sorted);
                row.item.iconKey = hovercard::GlyphIcon(row.iconKind);
                row.iconKey = itemicons::Key(*object, extra);
                row.item.rowMeter = row.condition;
                row.item.currency = copy.currencyIcon;
                const auto end = row.price.data() + row.price.size();
                const auto price = std::from_chars(row.price.data(), end, row.item.value);
                if (price.ec != std::errc{} || price.ptr != end || row.item.value <= 0) {
                    row.item.value = -1;
                    row.item.disabled = true;
                }
                if (extra) row.numbers.value = RE::BGSInventoryItemUtils::GetInventoryValue(object, *extra);
            }
        }
        bool opening{};
        std::string replaced;
        {
            std::lock_guard lock(g_mutex);
            if (g_shared.open && g_shared.owner != provider) replaced = g_shared.owner;
            opening = !g_shared.open || !replaced.empty();
            if (opening) ++g_shared.session;
            g_shared.owner = provider;
            g_shared.frame = std::move(copy);
            g_shared.open = true;
            g_shared.panel = settings::Effective()->GetBool("Workbench", "bConfirmPanel", true);
        }
        if (!replaced.empty()) Send(std::move(replaced), 0, "closed", 0);
        if (!opening || fusionui::IsOpen(g_window)) return;
        fusionui::SetPausesGame(g_window, !OverMenu());
        if (!fusionui::Open(g_window)) {
            spdlog::warn("repair: FusionUI refused the window for {}", provider);
            CloseWindow(true);
            return;
        }
        spdlog::info("repair: window opened for {} ({} rows)", provider, frame->rowCount);
    }

    void Hide(const char* provider) {
        {
            std::lock_guard lock(g_mutex);
            if (!g_shared.open || !provider || g_shared.owner != provider) return;
        }
        CloseWindow(false);
    }

    bool Showing() {
        std::lock_guard lock(g_mutex);
        return g_shared.open;
    }

    void BeforeLoad() { CloseWindow(true); }

    void Install() { fusionui::Register(g_window, {.name = "FusionHUDRepair", .modal = true, .pausesGame = true}); }
}
