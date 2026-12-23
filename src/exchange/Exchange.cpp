#include "pch.h"
#include "fusionui/screens/ConditionCards.h"
#include "exchange/Exchange.h"
#include "exchange/core/ExchangeRules.h"
#include "fusionhud/Codec.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "fusionui/fo4/Style.h"
#include "fusionui/screens/Inventory.h"
#include "fusionui/screens/InventoryModals.h"
#include "hud/Client.h"
#include "hud/ItemIcons.h"
#include "hud/Keybinds.h"
#include "hud/Providers.h"
#include "hud/UiText.h"
#include "lists/ItemSorter.h"
#include "lists/Lists.h"
#include "messagebox/QuickConfirm.h"
#include "transfer/Preview.h"

#include <imgui.h>

#include <format>
#include <mutex>

namespace fusionhud::exchange {
    namespace {
        namespace fo4 = fusionui::fo4;
        namespace screens = fusionui::screens;
        constexpr const char* kRenderer = "FusionHUDExchangePreview";

        // What the window shows; written on the main thread, copied by the render thread when `revision` moves.
        struct Shared {
            std::uint64_t session{}, revision{};
            std::string owner;
            Frame frame;
            std::vector<std::string> iconKeys;
            bool open{};
        };
        std::mutex g_mutex;
        Shared g_shared;

        // Main thread.
        // One per window: a new selection swaps the model in the live preview, as the trade window's does.
        transfer::Preview g_preview;

        Tab CategoryOf(const RE::TESBoundObject* object) {
            if (!object) return Tab::Misc;
            if (object->As<RE::TESObjectWEAP>()) return Tab::Weapons;
            if (object->As<RE::TESObjectARMO>()) return Tab::Apparel;
            if (object->As<RE::AlchemyItem>()) return Tab::Aid;
            if (object->As<RE::TESAmmo>()) return Tab::Ammo;
            if (const auto* misc = object->As<RE::TESObjectMISC>()) {
                if (misc->IsLooseMod()) return Tab::Mods;
                if (misc->componentData && !misc->componentData->empty()) return Tab::Junk;
            }
            return Tab::Misc;
        }

        void CloseWindow(bool notify);

        // Main thread. The window pauses the game and only its provider closes it, so it closes here when no provider
        // takes "close" (it unregistered) or the player asks twice.
        void CloseFor(const std::string& owner, bool notify) {
            {
                std::lock_guard lock(g_mutex);
                if (!g_shared.open || g_shared.owner != owner) return;
            }
            CloseWindow(notify);
        }

        // The provider hears the action on the main thread, outside the lock.
        void Send(std::string owner, std::uint64_t revision, std::string action, std::uint32_t row) {
            F4SE::GetTaskInterface()->AddTask([owner = std::move(owner), revision, action = std::move(action), row] {
                for (const auto& entry : providers::Snapshot())
                    if (entry.name == owner && FUSIONHUD_HAS(FUSIONHUD_Provider, &entry.provider, exchangeAction) && entry.provider.exchangeAction) {
                        providers::Call<&FUSIONHUD_Provider::exchangeAction>(entry, "exchangeAction", revision, action.c_str(), row);
                        return;
                    }
                if (action == "close") CloseFor(owner, false);
            });
        }

        // Main thread, each frame the window asks: the focused row's model at the window's preview slot.
        void ShowPreview(std::uint64_t session, const void* object, screens::PreviewSlot slot) {
            {
                std::lock_guard lock(g_mutex);
                if (!g_shared.open || g_shared.session != session) object = nullptr;
            }
            if (!object || !std::isfinite(slot.x) || !std::isfinite(slot.y) || slot.size <= 0 || slot.size > 1) {
                g_preview.Hide();
                return;
            }
            if (itemicons::Rendering()) {
                g_preview.Close();
                return;
            }
            auto* item = static_cast<RE::TESBoundObject*>(const_cast<void*>(object));
            const auto place = transfer::PlacePreview(slot, *item);
            g_preview.Show(item, nullptr, place.x, place.y, kRenderer, RE::UI_DEPTH_PRIORITY::kStandard3DModel, place.size);
            g_preview.Display();
        }

        enum class Command { Accept, Clear, MoveAll, Sort, Exit };
        struct HintSpec {
            Command command;
            const char* id;  // Keybindings id; Exit is navigation
            std::uint32_t pad;
            std::string key;
            std::string label;
            bool enabled;
        };

        HintSpec Spec(Command command, const char* id, std::string label, bool enabled) {
            return {command, id, keybinds::Pad(id), keybinds::KeyName(id), std::move(label), enabled};
        }

        class Window final : public Client {
        public:
            void OnContextCreated(const fusionui::FrameContext& frame) override {
                fo4::InitContext();
                fusionui::icons::Load(frame.d3d);
            }

            void Draw(const fusionui::FrameContext& frame) override {
                fusionui::icons::Load(frame.d3d);
                {
                    std::lock_guard lock(g_mutex);
                    if (!g_shared.open) return;
                    if (g_shared.session != session_) {
                        session_ = g_shared.session;
                        Reset();
                    }
                    if (g_shared.revision != revision_) {
                        revision_ = g_shared.revision;
                        closeAsked_ = false;
                        owner_ = g_shared.owner;
                        frame_ = g_shared.frame;
                        keys_ = g_shared.iconKeys;
                        icons_.assign(frame_.rows.size(), {});
                        iconRevision_ = 0;
                    }
                }
                RefreshIcons();
                const auto lists = lists::Settings();
                const bool tools = lists.enabled && lists.trade;
                const bool typing = ImGui::GetIO().WantTextInput;
                const auto nav = typing ? fo4::Nav{} : fo4::ReadNav();

                std::array<std::vector<std::size_t>, 2> listed;
                std::array<std::vector<screens::Item>, 2> items;
                std::array<std::vector<lists::Sort>, 2> pools, sorts;  // the columns shown, the sort cycle
                for (std::size_t side = 0; side < 2; ++side) {
                    const auto which = static_cast<Side>(side);
                    listed[side] = Listed(frame_, which, static_cast<Tab>(tab_), tools ? query_[side] : std::string{}, tools ? order_[side] : lists::Order{});
                    std::vector<lists::Stats> stats;
                    for (const auto at : listed[side]) stats.push_back(StatsOf(frame_.rows[at], which));
                    sorts[side] = lists::Pool(stats, lists.columns);
                    pools[side] = lists::BesidePrice(sorts[side]);
                    page_[side] %= lists::ColumnPages(pools[side], lists.pageSize);
                    const auto columns = lists::PageColumns(pools[side], page_[side], lists.pageSize);
                    for (std::size_t i = 0; i < listed[side].size(); ++i) {
                        const auto at = listed[side][i];
                        const auto& row = frame_.rows[at];
                        screens::Item item{.name = row.name,
                                           .count = static_cast<int>(Shown(frame_, row, which)),
                                           .disabled = !Affordable(frame_, row, which),
                                           .legendaryStars = static_cast<int>(row.stars),
                                           .weight = static_cast<float>(row.weight),
                                           .value = static_cast<int>(row.price),
                                           .currency = frame_.currency};
                        if (!row.countKnown && which == SourceSide(frame_)) item.count = 1;
                        item.iconRuns = icons_[at];
                        item.radBadge = row.radBadge;
                        for (const auto& line : row.card) item.stats.push_back({.label = line.label, .value = line.value});
                        if (tools)
                            for (const auto column : columns) item.cells.push_back(lists::Cell(stats[i], column));
                        items[side].push_back(std::move(item));
                    }
                    lists_[side].SetCount(static_cast<int>(items[side].size()));
                }
                if (items[column_].empty() && !items[1 - column_].empty()) column_ = 1 - column_;

                const bool busy = frame_.busy;
                const auto confirmation = Confirm(frame_);
                const std::array specs{
                    Spec(Command::Accept, "exchangeAcceptKey", fusionhud::i18n::Text("$ACCEPT", "ACCEPT"), !busy && confirmation.items > 0),
                    Spec(Command::Clear, "exchangeClearKey", fusionhud::i18n::Text("$FusionHUD_ClearCaps", "CLEAR"), !busy && confirmation.items > 0),
                    Spec(Command::MoveAll, "exchangeAllKey", fusionhud::i18n::Text("$FusionHUD_All", "ALL"), !busy && !items[column_].empty()),
                    Spec(Command::Sort, "exchangeSortKey", fusionhud::i18n::Text("$FusionHUD_Sort", "SORT"), tools),
                    HintSpec{Command::Exit, nullptr, FUSIONUI_PAD_B, "Tab", fusionhud::i18n::Text("$EXIT", "EXIT"), true}};
                std::vector<screens::Hint> hints;
                for (const auto& spec : specs) hints.push_back({spec.pad, spec.key.c_str(), spec.label.c_str(), spec.enabled});

                const auto total = Total(frame_);
                const auto after = After(frame_);
                const std::array<std::string, kTabLabels.size()> tabNames{
                    fusionhud::i18n::Text("$FusionHUD_All", "ALL"), fusionhud::i18n::Text("$InventoryCategoryWeapons", "WEAPONS"),
                    fusionhud::i18n::Text("$InventoryCategoryApparel", "APPAREL"), fusionhud::i18n::Text("$InventoryCategoryAid", "AID"),
                    fusionhud::i18n::Text("$InventoryCategoryMisc", "MISC"), fusionhud::i18n::Text("$InventoryCategoryJunk", "JUNK"),
                    fusionhud::i18n::Text("$InventoryCategoryMods", "MODS"), fusionhud::i18n::Text("$InventoryCategoryAmmo", "AMMO")};
                const auto enabled = TabsWithRows(frame_);
                const bool focused = !items[column_].empty() && lists_[column_].Selected() >= 0;
                const auto status = !frame_.notice.empty() ? frame_.notice : focused ? std::string{} : frame_.help;

                fo4::BeginMenu("##fusionhud-exchange", 0.0F, fo4::kFo76Stage);
                screens::TradeView view{.kind = screens::TradeKind::Barter,
                                        .tabs = tabNames,
                                        .tabEnabled = enabled,
                                        .tab = tab_,
                                        .tabKeys = {keybinds::ImKey("exchangePrevTabKey"), keybinds::ImKey("exchangeNextTabKey"),
                                                    keybinds::Pad("exchangePrevTabKey"), keybinds::Pad("exchangeNextTabKey")},
                                        .player = {.title = frame_.playerTitle, .currencyAmount = std::to_string(frame_.balance), .currency = frame_.currency},
                                        .other = {.title = frame_.otherTitle, .currencyAmount = std::to_string(after), .currency = frame_.currency},
                                        .playerItems = items[0],
                                        .otherItems = items[1],
                                        .playerList = &lists_[0],
                                        .otherList = &lists_[1],
                                        .column = column_,
                                        .corner = frame_.title,
                                        .hints = hints,
                                        .status = status,
                                        .interactive = !confirming_,
                                        .session = session_};
                view.player.footnote = std::vformat(fusionhud::i18n::Text("$FusionHUD_TradeTotal", "TOTAL {}"), std::make_format_args(total));
                view.other.footnote = fusionhud::i18n::Text("$FusionHUD_AfterTrade", "AFTER TRADE");
                const std::string searchHint = fusionhud::i18n::Text("$FusionHUD_SearchHint", "Search...");
                for (std::size_t side = 0; side < 2 && tools; ++side) {
                    auto& panel = side == 0 ? view.player : view.other;
                    {
                        panel.iconScale = lists.iconScale;
                        panel.columnDividers = lists.dividers;
                        const auto columns = lists::PageColumns(pools[side], page_[side], lists.pageSize);
                        for (std::size_t c = 0; c < columns.size(); ++c) {
                            panel.headings.emplace_back(lists::ColumnLabel(columns[c], lists.names));
                            if (columns[c] == order_[side].sort) panel.sortedHeading = static_cast<int>(c);
                        }
                        if (order_[side].sort == lists::Sort::Value) panel.sortedHeading = screens::kPriceHeading;
                        panel.descending = order_[side].descending;
                        if (const auto pages = lists::ColumnPages(pools[side], lists.pageSize); pages > 1) {
                            const auto page = page_[side] + 1;
                            panel.pager = std::vformat(fusionhud::i18n::Text("$FusionHUD_ColumnsPage", "Columns {}/{} >"), std::make_format_args(page, pages));
                        }
                    }
                    if (lists.search) {
                        panel.search = &query_[side];
                        panel.searchHint = searchHint;
                        panel.focusSearch = !confirming_ && !typing && column_ == static_cast<int>(side) && keybinds::KeyPressed("listSearchKey");
                    }
                }
                const auto result = screens::TradeMenu(view, confirming_ ? fo4::Nav{} : nav, nullptr, 0.0F);
                for (std::size_t side = 0; side < 2 && tools; ++side) {
                    const auto& list = side == 0 ? result.player : result.other;
                    if (list.pager) ++page_[side];
                    const auto columns = lists::PageColumns(pools[side], page_[side], lists.pageSize);
                    if (list.heading == screens::kPriceHeading) order_[side] = lists::Click(order_[side], lists::Sort::Value);
                    else if (list.heading >= 0 && static_cast<std::size_t>(list.heading) < columns.size())
                        order_[side] = lists::Click(order_[side], columns[static_cast<std::size_t>(list.heading)]);
                }
                if (confirming_) {
                    DrawConfirm(confirmation, nav);
                } else {
                    column_ = result.column;
                    if (result.tab >= 0) tab_ = result.tab;
                    const auto move = [&](int side, bool all) {
                        const int selected = lists_[side].Selected();
                        if (busy || selected < 0 || static_cast<std::size_t>(selected) >= listed[side].size()) return;
                        const auto which = static_cast<Side>(side);
                        const auto at = listed[side][static_cast<std::size_t>(selected)];
                        if (!all && !Affordable(frame_, frame_.rows[at], which)) return;
                        Send(owner_, frame_.revision, std::string{MoveAction(frame_, which, all)}, static_cast<std::uint32_t>(at));
                    };
                    const auto run = [&](Command command) {
                        switch (command) {
                            case Command::Accept:
                                if (confirmation.allowed && messagebox::quick::Skips(messagebox::quick::Prompt::Trade, messagebox::quick::Read()))
                                    Send(owner_, frame_.revision, "accept", 0);
                                else {
                                    confirming_ = true;
                                    confirmSelected_ = confirmation.allowed ? 0 : 1;
                                }
                                break;
                            case Command::Clear: Send(owner_, frame_.revision, "clear", 0); break;
                            case Command::MoveAll: move(column_, true); break;
                            case Command::Sort: {
                                const auto side = static_cast<std::size_t>(column_);
                                order_[side] = lists::Next(order_[side], sorts[side]);
                                page_[side] = lists::PageOf(pools[side], order_[side].sort, page_[side], lists.pageSize);
                                break;
                            }
                            case Command::Exit:
                                if (std::exchange(closeAsked_, true)) F4SE::GetTaskInterface()->AddTask([owner = owner_] { CloseFor(owner, true); });
                                else Send(owner_, frame_.revision, "close", 0);
                                break;
                        }
                    };
                    if (!result.inputConsumed) {
                        if (result.player.activated >= 0) move(0, false);
                        else if (result.other.activated >= 0) move(1, false);
                        else if (result.hint >= 0 && static_cast<std::size_t>(result.hint) < specs.size() && specs[result.hint].enabled)
                            run(specs[result.hint].command);
                        else if (nav.cancel) run(Command::Exit);
                        else if (!typing)
                            for (const auto& spec : specs) {
                                if (spec.enabled && spec.id && keybinds::ImPressed(spec.id)) {
                                    run(spec.command);
                                    break;
                                }
                            }
                    }
                }
                fo4::EndMenu();

                const void* preview{};
                if (const int selected = lists_[column_].Selected(); !confirming_ && frame.focused && result.preview && selected >= 0 &&
                                                                    static_cast<std::size_t>(selected) < listed[column_].size())
                    preview = frame_.rows[listed[column_][static_cast<std::size_t>(selected)]].preview;
                if (preview || shownPreview_) {
                    const auto slot = result.preview.value_or(screens::PreviewSlot{});
                    F4SE::GetTaskInterface()->AddTask([session = session_, preview, slot] { ShowPreview(session, preview, slot); });
                }
                shownPreview_ = preview != nullptr;
            }

        private:
            void Reset() {
                tab_ = 0;
                column_ = 0;
                lists_ = {};
                query_ = {};
                order_ = {};
                page_ = {};
                confirming_ = false;
                revision_ = 0;
            }

            lists::Stats StatsOf(const Row& row, Side side) const {
                lists::Stats stats;
                stats.weight = row.weight;
                stats.value = row.price;
                lists::SetCount(stats, row.countKnown || side != SourceSide(frame_) ? static_cast<double>(Shown(frame_, row, side)) : -1.0);
                return stats;
            }

            void RefreshIcons() {
                const auto revision = itemicons::Revision();
                if (revision == iconRevision_) return;
                iconRevision_ = revision;
                for (std::size_t i = 0; i < keys_.size() && i < icons_.size(); ++i)
                    if (!keys_[i].empty())
                        if (auto found = itemicons::Find(keys_[i]); found.known && !found.pending) icons_[i] = std::move(found.runs);
            }

            void DrawConfirm(const Confirmation& confirmation, const fo4::Nav& nav) {
                const auto items = std::vformat(confirmation.items == 1 ? fusionhud::i18n::Text("$FusionHUD_ItemCountOne", "{} item")
                                                                        : fusionhud::i18n::Text("$FusionHUD_ItemCount", "{} items"),
                                                std::make_format_args(confirmation.items));
                const auto value = std::to_string(confirmation.total);
                const auto ok = fusionhud::i18n::Text("$OK", "OK"), cancel = fusionhud::i18n::Text("$FusionHUD_Cancel", "CANCEL");
                const std::array<const char*, 2> buttons{ok.c_str(), cancel.c_str()};
                const auto header = frame_.buying ? fusionhud::i18n::Text("$FusionHUD_ConfirmPurchaseCaps", "CONFIRM PURCHASE")
                                                  : fusionhud::i18n::Text("$FusionHUD_ConfirmSaleCaps", "CONFIRM SALE");
                const int chosen = screens::Confirm({.header = header,
                                                     .item = items,
                                                     .value = value,
                                                     .currency = frame_.currency,
                                                     .warning = frame_.warning,
                                                     .buttons = buttons,
                                                     .disabled = confirmation.allowed ? -1 : 0},
                                                    confirmSelected_, nav);
                if (chosen == 0 && confirmation.allowed) Send(owner_, frame_.revision, "accept", 0);
                if (chosen >= 0) confirming_ = false;
            }

            std::uint64_t session_{}, revision_{}, iconRevision_{};
            std::string owner_;
            bool closeAsked_{};  // "close" sent and no new frame since
            Frame frame_;
            std::vector<std::string> keys_;
            std::vector<itemicons::Runs> icons_;
            int tab_{}, column_{}, confirmSelected_{};
            bool confirming_{}, shownPreview_{};
            std::array<fo4::ListModel, 2> lists_{};
            std::array<std::string, 2> query_{};
            std::array<lists::Order, 2> order_{};
            std::array<std::size_t, 2> page_{};
        };
        Window g_window;

        // Main thread: closes the window; `notify` tells the owner it went away without its exchangeHide.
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
            fusionui::Close(g_window);
            g_preview.Close();
            if (notify) Send(std::move(owner), revision, "closed", 0);
        }

        Frame Copy(const FUSIONHUD_ExchangeFrame& c, std::vector<std::string>& keys) {
            Frame frame{.revision = c.revision,
                        .buying = c.buying != 0,
                        .finiteStock = c.finiteStock != 0,
                        .busy = c.busy != 0,
                        .balance = c.balance,
                        .balanceCap = c.balanceCap,
                        .title = codec::Text(c.title),
                        .playerTitle = codec::Text(c.playerTitle),
                        .otherTitle = codec::Text(c.otherTitle),
                        .help = codec::Text(c.help),
                        .notice = codec::Text(c.notice),
                        .warning = codec::Text(c.warning)};
            if (c.currency && *c.currency) frame.currency = c.currency;
            const auto list = lists::Settings();
            const bool tools = list.enabled && list.trade, icons = tools && list.icons;
            for (std::uint32_t i = 0; codec::Readable(c.rows) && i < c.rowCount; ++i) {
                const auto& row = codec::At(c.rows, i);
                if (!codec::Readable(&row)) continue;
                auto* object = static_cast<RE::TESBoundObject*>(const_cast<void*>(row.object));
                const auto category = row.category > FUSIONHUD_EXCHANGE_ALL && row.category <= FUSIONHUD_EXCHANGE_AMMO ? static_cast<Tab>(row.category) : CategoryOf(object);
                const auto sorted = itemsorter::Of(object, codec::Text(row.name));
                frame.rows.push_back({.name = sorted.name,
                                      .count = row.count,
                                      .selected = row.selected,
                                      .price = row.price,
                                      .stars = row.stars,
                                      .category = category,
                                      .weight = std::isfinite(row.weight) && row.weight >= 0 ? row.weight : -1.0,
                                      .countKnown = row.countKnown != 0,
                                      .object = row.object,
                                      .extra = row.extra,
                                      .preview = row.preview,
                                      .group = sorted.group});
                if (tools && object) {
                    auto& added = frame.rows.back();
                    if (list.radBadge) added.radBadge = lists::RadBadge(object);
                    auto stats = lists::FormStats(*object, static_cast<RE::ExtraDataList*>(const_cast<void*>(row.extra)));
                    stats.weight = added.weight;
                    stats.value = added.price;
                    added.card = lists::CardExtras(list, stats, object, false);
                }
                const auto tag = itemsorter::IconKey(object, sorted);
                keys.push_back(icons && object ? !tag.empty() ? tag : itemicons::Key(*object, static_cast<const RE::ExtraDataList*>(row.extra)) : std::string{});
            }
            return frame;
        }
    }

    void Show(const char* provider, const FUSIONHUD_ExchangeFrame* frame) {
        if (!provider || !*provider || !codec::Readable(frame)) return;
        std::vector<std::string> keys;
        auto copy = Copy(*frame, keys);
        bool opening{};
        std::string replaced;
        {
            std::lock_guard lock(g_mutex);
            if (g_shared.open && g_shared.owner != provider) replaced = g_shared.owner;
            opening = !g_shared.open || !replaced.empty();
            if (opening) ++g_shared.session;
            g_shared.owner = provider;
            g_shared.frame = std::move(copy);
            g_shared.iconKeys = std::move(keys);
            ++g_shared.revision;
            g_shared.open = true;
        }
        if (!replaced.empty()) Send(std::move(replaced), 0, "closed", 0);
        if (!opening || fusionui::IsOpen(g_window)) return;
        if (!fusionui::Open(g_window)) {
            spdlog::warn("exchange: FusionUI refused the window for {}", provider);
            CloseWindow(true);
            return;
        }
        spdlog::info("exchange: window opened for {} ({} rows)", provider, frame->rowCount);
    }

    void Hide(const char* provider) {
        {
            std::lock_guard lock(g_mutex);
            if (!g_shared.open || !provider || g_shared.owner != provider) return;
        }
        CloseWindow(false);
    }

    void BeforeLoad() { CloseWindow(true); }

    void Install() { fusionui::Register(g_window, {.name = "FusionHUDExchange", .modal = true, .pausesGame = true}); }
}
