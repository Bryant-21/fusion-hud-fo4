#include "styles/RightCondition.h"
#include "styles/ConditionLabel.h"
#include "fusionui/Icons.h"
#include <charconv>
#include "styles/fo76/Inventory.h"
#include "fusionui/screens/ConditionCards.h"
#include "repair/core/RepairRules.h"
#include "legends/ChoiceView.h"
#include "fusionui/FusionUI.h"
#include "fusionui/UiColors.h"
#include "hud/Keybinds.h"
#include "hud/UiText.h"
#include "messagebox/core/MessageBox.h"
#include "styles/common/MenuParts.h"
#include "styles/HudWidgets.h"

#include <algorithm>
#include <cmath>

namespace fusionhud::legends::view {
using namespace menuparts;
using fusionui::fo4::Hint;
namespace keybinds = fusionhud::keybinds;

namespace {
// A list's scroll position as a thumb on a thin rule down its left side (list_box.xml lb_scrollbar).
void ScrollRule(float x, float top, float height, int first, int visible, int count, ImU32 ink)
{
    if (count <= visible) return;
    Box(x, top, 1, height, Fade(ink, 0.35F));
    const float thumb = std::max(height * static_cast<float>(visible) / static_cast<float>(count), 16.0F);
    const float at = (height - thumb) * static_cast<float>(first) / static_cast<float>(count - visible);
    Box(x - 1, top + at, 3, thumb, ink);
}

int Wheel() { return ImGui::GetIO().MouseWheel > 0 ? -1 : ImGui::GetIO().MouseWheel < 0 ? 1 : 0; }

bool MouseMoved() { return ImGui::GetIO().MouseDelta.x != 0 || ImGui::GetIO().MouseDelta.y != 0; }

// FNV's level-up page, in 720-line stage units: LUM_MainRect (1024 x 800 of FNV's 960 lines) centred. Every page here
// (Oblivion's list too) is this one box at frames::kScreenBoxTop.
namespace fnv {
constexpr float width = 768, height = 600, pitch = 34, listInset = 12, listWidth = 352, infoGap = 14;
}

struct Layout {
    float x, top, cx, listX, listTop, listBottom, rx, rw;
    int visible;
};

Layout PageLayout(std::string_view title, ImU32 ink)
{
    using namespace fnv;
    const float cx = Width() / 2, x = cx - width / 2, top = frames::kScreenBoxTop;
    const float contentTop = frames::TitledPanel(x, top, width, height, title, ink, true);
    const float listBottom = top + height - 16;
    const float rx = x + listInset + listWidth + infoGap + 10;
    return {x, top, cx, x + listInset + 6, contentTop, listBottom, rx, x + width - rx - 20,
            static_cast<int>((listBottom - contentTop) / pitch)};
}

// LUM_SelectionInfoRect: the description between two rules and the point counter under the lower one.
void InfoBox(const Layout& at, float infoTop, std::string_view description, std::string_view status, ImU32 ink)
{
    const float counterY = at.listBottom - (Classic() ? 48 : 34), ruleB = counterY - 12;
    Line(at.rx - 6, infoTop, at.rx + at.rw + 6, infoTop, ink, Classic() ? 2.0F : 1.0F);
    Line(at.rx - 6, ruleB, at.rx + at.rw + 6, ruleB, ink, Classic() ? 2.0F : 1.0F);
    kit::Canvas()->PushClipRect(At(at.rx, infoTop + 4), At(at.rx + at.rw, ruleB - 4), true);
    Wrapped(at.rx, infoTop + 14, 18, at.rw, description, ink, false, Align::Left);
    kit::Canvas()->PopClipRect();
    Text(at.rx + at.rw / 2, counterY, Classic() ? 26.0F : 20.0F, Caption(std::string(status)), ink, Align::Center, true, at.rw);
}

ImU32 ListRow(Rect box, int i, int& selected, bool armed, bool dim, ImU32 ink, bool& clicked)
{
    clicked = false;
    if (Hover(box)) {
        if (MouseMoved()) selected = i;
        if (armed && Click(box)) {
            selected = i;
            clicked = true;
        }
    }
    if (i == selected) Highlight(box, ink);
    const auto color = i == selected ? OnHighlight(ink) : ink;
    return Fade(color, dim ? 0.45F : 1.0F);
}
}

Input Draw(const Screen& screen, int& selected, std::span<const Hint> hints, bool armed)
{
    constexpr float kWidth = fnv::width, kHeight = fnv::height, kPitch = 28;
    constexpr int kVisibleRows = 14;
    const auto ink = fusionui::fo76::theme::MenuInk();
    const float cx = Width() / 2, x = cx - kWidth / 2, top = frames::kScreenBoxTop;
    frames::MenuPlate(screen.title);
    const float contentTop = frames::TitledPanel(x, top, kWidth, kHeight, screen.title, ink, true);
    Text(cx, TextTop(contentTop, 28, 16, false), 16, screen.status, Fade(ink, 0.85F), Align::Center, false, kWidth - 40);

    const auto nav = kit::ReadNav();
    const int count = static_cast<int>(screen.rows.size());
    selected = messagebox::Move(selected, nav.dy + (armed ? Wheel() : 0), count);
    const int first = messagebox::FirstVisible(selected, count, kVisibleRows);
    Input input;
    const float listTop = contentTop + 34;
    float y = listTop;
    for (int i = first; i < count && i < first + kVisibleRows; ++i, y += kPitch) {
        const auto& row = screen.rows[static_cast<std::size_t>(i)];
        const Rect box{x + 24, y, kWidth - 48, kPitch - 3};
        bool clicked{};
        const auto color = ListRow(box, i, selected, armed, row.dim, ink, clicked);
        input.accept = input.accept || clicked;
        float labelX = box.x + 10;
        if (row.box) {
            const float size = 12, top = box.y + (box.height - size) / 2;
            if (row.checked) Box(labelX, top, size, size, color);
            else kit::Canvas()->AddRect(At(labelX, top), At(labelX + size, top + size), color, 0, 0, Px(1));
            labelX += size + 10;
        }
        const float textY = TextTop(box.y, box.height, 17, false);
        Text(labelX, textY, 17, row.label, color, Align::Left, false, box.width * 0.6F);
        Text(box.x + box.width - 10, textY, 17, row.value, color, Align::Right, false, box.width * 0.35F);
    }
    ScrollRule(x + 14, listTop, kVisibleRows * kPitch, first, kVisibleRows, count, ink);

    const float descTop = listTop + kVisibleRows * kPitch + 16, descBottom = top + kHeight - 14;
    Box(x + 24, descTop - 6, kWidth - 48, 1, Fade(ink, 0.5F));
    kit::Canvas()->PushClipRect(At(x, descTop), At(x + kWidth, descBottom), true);
    Wrapped(x + 34, descTop + 4, 15, kWidth - 68, screen.description, ink, false, Align::Left);
    kit::Canvas()->PopClipRect();

    input.hint = ScreenHints(hints, ink, armed);
    if (!armed) return {};
    input.accept = input.accept || nav.accept;
    input.cancel = nav.cancel;
    input.dx = nav.dx;
    input.next = keybinds::ImPressed("choiceNextKey");
    return input;
}

namespace {
void ServiceInventory(const repair::Frame& frame, repair::ServiceList& state, int& selected, Input& input, const fusionui::screens::Nav& nav,
                      const lists::Options& options, bool armed, const std::string& condition)
{
    namespace ui = fusionui::screens;
    const bool fo76 = FamilyNow() == Family::Fallout76;
    ui::Panel panel{.title = frame.vendorName, .weight = frame.weight, .currencyAmount = frame.caps};
    if (!frame.currencyIcon.empty()) panel.currency = frame.currencyIcon;
    std::string adjustment;
    auto adjustmentInk = fusionui::fo76::theme::MenuInk();
    if (!frame.adjustmentLabel.empty()) {
        adjustment = std::format("({} {}{}%)", frame.adjustmentLabel, frame.adjustmentPercent > 0 ? "+" : "", frame.adjustmentPercent);
        if (frame.adjustmentPercent) adjustmentInk = ui::Delta{.good = frame.adjustmentPercent < 0}.Ink();
    }
    std::array<bool, 4> enabled{true};
    for (const auto& row : frame.rows) enabled[row.category] = true;
    if (!enabled[state.tab]) state.tab = 0;
    const int tab = fo76 ? fusionui::fo76::TabBar(frame.tabs, state.tab, enabled, keybinds::KeyName("serviceTabPrevKey") + ")", keybinds::KeyName("serviceTabNextKey") + ")",
                                                {keybinds::ImKey("serviceTabPrevKey"), keybinds::ImKey("serviceTabNextKey"), keybinds::Pad("serviceTabPrevKey"), keybinds::Pad("serviceTabNextKey")})
                         : ui::TabBar(frame.tabs, state.tab, enabled);
    if (armed && tab >= 0) {
        state.tab = tab;
        state.page = 0;
        state.source = -1;
        state.search.clear();
    }
    panel.search = options.search ? &state.search : nullptr;
    panel.searchHint = i18n::Text("$FusionHUD_SearchHint", "Search...");
    panel.columnDividers = options.dividers;
    panel.iconScale = options.iconScale;
    std::vector<int> indices;
    std::vector<lists::Stats> stats;
    for (std::size_t i = 0; i < frame.rows.size(); ++i) {
        const auto& row = frame.rows[i];
        if (state.tab && row.category != state.tab) continue;
        if (state.damagedOnly && row.condition >= row.after) continue;
        if (panel.search && !lists::Matches(row.name, state.search)) continue;
        indices.push_back(static_cast<int>(i));
        stats.push_back(row.numbers);
    }
    const auto pool = lists::BesidePrice(lists::Pool(stats, options.columns));
    const auto pages = lists::ColumnPages(pool, options.pageSize);
    if (state.cycleSort) {
        state.cycleSort = false;
        if (!state.sortCondition && state.order.sort == lists::Sort::Game) {
            state.sortCondition = true;
            state.order = {};
        } else {
            const auto found = std::ranges::find(pool, state.order.sort);
            if (state.order.sort == lists::Sort::Value) state.order = {};
            else if (state.sortCondition && !pool.empty()) state.order = {pool.front(), true};
            else if (found != pool.end() && found + 1 != pool.end()) state.order = {*(found + 1), true};
            else state.order = {lists::Sort::Value, true};
            state.sortCondition = false;
        }
        state.page = lists::PageOf(pool, state.order.sort, state.page, options.pageSize);
    }
    state.page %= pages;
    const auto columns = lists::PageColumns(pool, state.page, options.pageSize);
    for (auto column : columns) {
        if (state.order.sort == column) panel.sortedHeading = static_cast<int>(panel.headings.size());
        panel.headings.push_back(lists::ColumnLabel(column, options.names));
    }
    if (state.sortCondition) panel.sortedHeading = fusionui::fo76::kConditionHeading;
    else if (state.order.sort == lists::Sort::Value) panel.sortedHeading = fusionui::fo76::kPriceHeading;
    panel.descending = state.order.descending;
    if (pages > 1) {
        const auto page = state.page + 1;
        panel.pager = std::vformat(i18n::Text("$FusionHUD_ColumnsPage", "Columns {}/{} >"), std::make_format_args(page, pages));
    }
    if (const auto total = options.shownWeight ? lists::TotalWeight(stats) : std::nullopt) {
        const auto weight = lists::Cell({.weight = *total, .count = 1}, lists::Sort::Weight);
        panel.footnote = std::vformat(i18n::Text("$FusionHUD_ShownWeight", "SHOWN WT {}"), std::make_format_args(weight));
    }
    const auto keyOf = [&](int index) -> double {
        const auto& row = frame.rows[index];
        if (state.sortCondition) return row.condition;
        if (state.order.sort == lists::Sort::Value) return row.price.empty() ? -1 : row.item.value;
        return lists::Key(row.numbers, state.order.sort);
    };
    if (state.sortCondition || state.order.sort != lists::Sort::Game)
        std::stable_sort(indices.begin(), indices.end(), [&](int a, int b) {
            const auto x = keyOf(a);
            const auto y = keyOf(b);
            if (x < 0 || y < 0) return x >= 0 && y < 0;
            return state.order.descending ? x > y : x < y;
        });
    std::vector<ui::Item> items;
    std::vector<float> thresholds;
    for (int index : indices) {
        const auto& row = frame.rows[index];
        auto& item = items.emplace_back(row.item);
        if (item.name.empty()) item.name = row.name;
        if (static_cast<std::size_t>(index) < state.pending.size() && state.pending[index])
            item.name = std::format("[{}] {}", i18n::Text("$FusionHUD_TradeOffer", "Offer"), item.name);
        if (!options.icons) {
            item.iconKey.clear();
            item.iconRuns.clear();
        }
        if (!options.iconColors || item.disabled) item.iconTint = 0;
        for (auto column : columns) item.cells.push_back(lists::Cell(row.numbers, column));
        thresholds.push_back(row.threshold);
    }
    state.model.SetCount(static_cast<int>(items.size()));
    const auto it = std::find(indices.begin(), indices.end(), state.source);
    if (!indices.empty()) state.model.Select(it == indices.end() ? 0 : static_cast<int>(it - indices.begin()));
    if (!fo76 && !adjustment.empty()) panel.title += " " + adjustment;
    const auto listNav = !armed || ImGui::GetIO().WantTextInput ? ui::Nav{} : nav;
    const auto result = fo76 ? fusionui::fo76::SingleInventoryPanel(panel, items, state.model, listNav, 842, condition, thresholds, armed, frame.costLabel)
                             : ui::InventoryPanel(ui::Side::Player, panel, items, state.model, true, listNav, true);
    if (fo76 && !adjustment.empty()) {
        auto name = panel.title;
        for (auto& c : name) if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
        const float x = 80.0F + kit::TextWidth(34.0F, name, true, 0.2F);
        const float available = (885.2F - x) / Scale() - std::min(175.0F, TextWidth(17, frame.serviceSkill, true)) - 10;
        if (available > 30)
            Text(x / Scale(), 242 / Scale(), 14, adjustment, adjustmentInk, Align::Left, true, available);
    }
    if (result.pager) state.page = (state.page + 1) % pages;
    if (result.heading == fusionui::fo76::kConditionHeading) {
        const bool reverse = state.sortCondition && !state.order.descending;
        state.sortCondition = !state.sortCondition || reverse;
        state.order = {lists::Sort::Game, reverse};
    } else if (result.heading == fusionui::fo76::kPriceHeading || static_cast<std::size_t>(result.heading) < columns.size()) {
        state.sortCondition = false;
        const auto key = result.heading == fusionui::fo76::kPriceHeading ? lists::Sort::Value : columns[result.heading];
        state.order = lists::Click(state.order, key);
    }
    const int pos = result.activated >= 0 ? result.activated : state.model.Selected();
    selected = state.source = pos >= 0 && pos < static_cast<int>(indices.size()) ? indices[pos] : -1;
    input.accept = result.activated >= 0;
}
}

Input DrawService(const fusionhud::repair::Frame& frame, fusionhud::repair::ServiceList& state, int& selected, std::span<const Hint> hints,
                  const lists::Options& options, bool armed)
{
    const auto ink = fusionui::fo76::theme::MenuInk();
    const auto accent = FamilyNow() == Family::Fallout76 ? fusionui::fo76::theme::Hud(fusionui::fo76::theme::Gold) : ink;
    frames::MenuPlate(frame.serviceLabel.empty() ? frame.title : frame.serviceLabel);
    const auto condition = fusionui::styles::ConditionLabel();
    constexpr float top = 68, bottom = 628, pitch = 28;
    const float width = std::min(Width() * 0.93F, 1300.0F), left = (Width() - width) / 2;
    const bool trade = !frame.vendorName.empty(), fo76 = trade && FamilyNow() == Family::Fallout76;
    const float panelW = fo76 ? 561.33F : width * 0.414F, listWidth = panelW - 22, listX = left + 11;
    const auto nav = kit::ReadNav();
    const int count = static_cast<int>(frame.rows.size());
    Input input;
    const auto cap = [&](float x, float y, ImU32 color) {
        if (!frame.currencyIcon.empty()) fusionui::icons::Draw(kit::Canvas(), frame.currencyIcon, At(x, y), Px(15), color);
    };
    if (trade) {
        ServiceInventory(frame, state, selected, input, nav, options, armed, condition);
        if (fo76) Text((59.2F + 842 - 16) / Scale(), 239 / Scale(), 17, frame.serviceSkill, accent, Align::Right, true, 175);
    } else {
        const float header = frames::TitledPanel(left, top, panelW, bottom - top, frame.vendorName.empty() ? frame.title : frame.vendorName, ink, true);
        const float listTop = header + 27, end = listX + listWidth;
        const int visible = static_cast<int>((bottom - listTop - 42) / pitch);
        const float barW = std::min(88.0F, listWidth * 0.21F), barX = end - 82 - barW;
        Text(barX + barW / 2, header, 14, condition, ink, Align::Center, true, barW);
        Text(end - 6, header, 14, frame.costLabel, ink, Align::Right, true, 76);
        Line(listX, listTop - 4, end, listTop - 4, Fade(ink, 0.38F), 1);
        Line(listX, bottom - 39, end, bottom - 39, Fade(ink, 0.38F), 1);
        Text(end - 28, bottom - 31, 17, frame.notice, ink, Align::Right, true, listWidth - 34);
        cap(end - 12, bottom - 20, ink);
        std::vector<std::size_t> indices;
        int cursor = 0;
        for (int i = 0; i < count; ++i) {
            if (state.damagedOnly && frame.rows[i].condition >= frame.rows[i].after) continue;
            if (selected == i) cursor = static_cast<int>(indices.size());
            indices.push_back(i);
        }
        const auto shown = static_cast<int>(indices.size());
        if (shown) cursor = messagebox::Move(cursor, armed ? nav.dy + Wheel() : 0, shown);
        const int first = messagebox::FirstVisible(cursor, shown, visible);
        const auto meter = [](float x, float y, float w, float h, float value, float threshold, ImU32 color) {
            auto* canvas = kit::Canvas();
            canvas->AddRect(At(x, y), At(x + w, y + h), color, 0, 0, Px(1));
            fusionui::styles::RightCondition(canvas, At(x + 3, y + 3), At(x + w - 3, y + h - 3), value, threshold, color);
        };
        float y = listTop;
        for (int i = first; i < shown && i < first + visible; ++i, y += pitch) {
            const auto& row = frame.rows[indices[i]];
            const Rect box{listX, y, listWidth, pitch - 3};
            bool clicked{};
            const auto color = ListRow(box, i, cursor, armed, false, ink, clicked);
            input.accept |= clicked;
            auto name = row.name;
            if (indices[i] < state.pending.size() && state.pending[indices[i]])
                name = std::format("[{}] {}", i18n::Text("$FusionHUD_TradeOffer", "Offer"), name);
            if (row.item.locked) name = "[L] " + name;
            Text(listX + 7, TextTop(y, box.height, 16, false), 16, name, color, Align::Left, false, barX - listX - 15);
            meter(barX, y + 6, barW, 13, row.condition, row.threshold, color);
            const auto priceInk = row.insufficient && i != cursor ? fusionui::uicolors::Color(fusionui::uicolors::Role::Warning, IM_COL32(255, 140, 100, 255)) : color;
            Text(end - 22, TextTop(y, box.height, 16, true), 16, row.price, priceInk, Align::Right, true, 54);
            cap(end - 10, y + 12, priceInk);
        }
        ScrollRule(listX - 6, listTop, visible * pitch, first, visible, shown, ink);
        selected = shown ? static_cast<int>(indices[cursor]) : -1;
    }
    if (selected >= 0 && selected < count) {
        const auto& row = frame.rows[static_cast<std::size_t>(selected)];
        const float cx = left + (width + panelW) / 2, area = width - panelW - 44;
        const float gap = std::clamp(area * 0.22F, 94.0F, 144.0F);
        const float cardW = fo76 ? 289.0F / Scale() : (area - gap) / 2;
        // The other styles' cards are wider than half the room: they show the repaired card alone, its gains marked, under the price.
        const bool single = trade && !fo76;
        const bool quoted = row.repairable && !row.item.disabled && row.condition < row.after && !row.price.empty();
        const float cardBottom = fo76 ? 909.3F / Scale() : bottom;
        const auto card = [&](bool after) {
            fusionui::screens::Item item;
            item.condition = after ? row.after : row.condition;
            item.weight = static_cast<float>(row.numbers.weight);
            for (std::size_t j = 0; j < row.stats.size(); ++j) {
                const auto& stat = row.stats[j];
                const auto& amount = after ? stat.after : stat.before;
                fusionui::screens::Delta delta;
                if (after) {
                    const auto parse = [](const std::string& text, int& number) {
                        const auto end = text.data() + text.size();
                        const auto result = std::from_chars(text.data(), end, number);
                        return result.ec == std::errc{} && result.ptr == end;
                    };
                    int before{}, repaired{};
                    if (parse(stat.before, before) && parse(stat.after, repaired) && before != repaired)
                        delta = {std::format("{:+}", static_cast<long long>(repaired) - before), repaired > before};
                }
                if (stat.isValue) {
                    item.valueDelta = delta;
                    const auto parsed = std::from_chars(amount.data(), amount.data() + amount.size(), item.value);
                    if (parsed.ec == std::errc{} && parsed.ptr == amount.data() + amount.size()) continue;
                    item.value = -1;
                }
                item.stats.push_back({stat.label, amount, {}, stat.icon, 0, delta});
            }
            const float center = !quoted || single ? cx : cx + (after ? 1 : -1) * (cardW + gap) / 2;
            const std::string_view heading = quoted ? std::string_view(after ? frame.afterLabel : frame.beforeLabel) : std::string_view{};
            if (fo76)
                return fusionui::fo76::TitledItemCard(item, center * Scale(), cardBottom * Scale(), row.threshold, heading) / Scale();
            const float y = fusionui::screens::ItemCard(item, center * Scale(), cardBottom * Scale(),
                fusionui::screens::CardLook::Trade, row.threshold) / Scale();
            Text(center, y - 26, 18, heading, accent, Align::Center, true, cardW);
            return y;
        };
        const float cardY = single && quoted ? card(true) : !quoted ? card(false) : std::min(card(false), card(true));
        const float mid = single ? cardY - 50 : (cardBottom + cardY) / 2;
        // Below the other styles' tab bar.
        const float nameY = fo76 ? 100.0F : single ? top + 50 : top;
        Text(cx, nameY, 21, row.name, accent, Align::Center, true, area);
        if (single) Text(cx, nameY + 26, 15, frame.serviceSkill, ink, Align::Center, true, area);
        const auto display = ImGui::GetIO().DisplaySize;
        if (display.x > 0 && display.y > 0) {
            const float modelBottom = single && quoted ? mid - 60 : cardY + 8;
            const auto center = At(cx, (nameY + modelBottom) / 2);
            input.modelX = center.x / display.x;
            input.modelY = center.y / display.y;
            input.modelSize = Px(std::min(264.0F, modelBottom - nameY - (single ? 60 : 102))) / display.y;
        }
        if (quoted) {
            const float x0 = cx - gap / 2 + 9, x1 = cx + gap / 2 - 22;
            const float delta = std::round(row.after * 100) - std::round(row.condition * 100);
            Text(cx, mid - 53, 18, std::format("{:+.0f}%", delta), fusionui::screens::Delta{}.Ink(), Align::Center, true, gap - 8);
            Box(x0, mid - 19, x1 - x0, 38, IM_COL32(0, 0, 0, 150));
            const auto pay = fusionhud::i18n::Text("$FusionHUD_YouPay", "You pay");
            const float center = (x0 + x1) / 2;
            const float labelW = std::min(TextWidth(14, pay, true), x1 - x0 - 20);
            Line(x0, mid - 19, center - labelW / 2 - 5, mid - 19, ink, 2);
            Line(center + labelW / 2 + 5, mid - 19, x1, mid - 19, ink, 2);
            Text(center, mid - 28, 14, pay, ink, Align::Center, true, x1 - x0 - 20);
            Line(x0, mid + 19, x1, mid + 19, ink, 2);
            Line(x0, mid - 19, x0, mid + 19, ink, 2);
            kit::Canvas()->AddTriangleFilled(At(x1, mid - 24), At(x1 + 15, mid), At(x1, mid + 24), ink);
            const auto& amount = row.price.empty() ? row.value : row.price;
            const float icon = frame.currencyIcon.empty() ? 0.0F : 21.0F;
            const float amountW = x1 - x0 - icon - 8;
            const float start = center - (std::min(TextWidth(18, amount, true), amountW) + icon) / 2;
            cap(start + 8, mid + 4, ink);
            Text(start + icon, TextTop(mid - 12, 32, 18, true), 18, amount, ink, Align::Left, true, amountW);
        }

    }
    input.hint = ScreenHints(hints, ink, armed);
    if (!armed) return {};
    if (trade && ImGui::GetIO().WantTextInput) return {};
    if (!trade) input.accept |= nav.accept;
    input.cancel = nav.cancel;
    return input;
}

Input DrawChoice(const Screen& screen, int& selected, std::span<const Hint> hints, bool armed)
{
    using namespace fnv;
    const ImU32 ink = fusionui::fo76::theme::MenuInk();
    frames::MenuPlate(screen.title);
    const auto at = PageLayout(screen.title, ink);

    const auto nav = kit::ReadNav();
    const int count = static_cast<int>(screen.rows.size());
    selected = messagebox::Move(selected, nav.dy + (armed ? Wheel() : 0), count);
    const int first = messagebox::FirstVisible(selected, count, at.visible);
    Input input;
    float y = at.listTop;
    for (int i = first; i < count && i < first + at.visible; ++i, y += pitch) {
        const auto& row = screen.rows[static_cast<std::size_t>(i)];
        const Rect box{at.listX, y, listWidth, pitch - 3};
        bool clicked{};
        const auto color = ListRow(box, i, selected, armed, row.dim, ink, clicked);
        input.accept = input.accept || clicked;
        // LUM_Template_ItemMarker: a filled square at the row's left on a chosen row; the name starts after it.
        if (row.checked) Box(box.x + 10, y + (pitch - 3 - 12) / 2, 12, 12, color);
        else if (row.box) kit::Canvas()->AddRect(At(box.x + 10, y + (pitch - 3 - 12) / 2), At(box.x + 22, y + (pitch - 3 - 12) / 2 + 12), Fade(color, 0.6F), 0, 0, Px(1));
        const float textY = TextTop(box.y, box.height, 19, false);
        Text(box.x + 32, textY, 19, row.label, color, Align::Left, false, row.value.empty() ? listWidth - 42 : listWidth * 0.55F);
        if (row.bar >= 0) {
            const float barX = box.x + listWidth - 150, barY = y + 9, barW = 80, barH = pitch - 21;
            kit::Canvas()->AddRect(At(barX, barY), At(barX + barW, barY + barH), color, 0, 0, Px(1));
            if (row.conditionThreshold >= 0) {
                fusionui::styles::RightCondition(kit::Canvas(), At(barX + 2, barY + 2), At(barX + barW - 2, barY + barH - 2),
                                                 row.bar, row.conditionThreshold, color);
            } else Box(barX + 2, barY + 2, (barW - 4) * std::clamp(row.bar, 0.0F, 1.0F), barH - 4, color);
        }
        Text(box.x + listWidth - 10, textY, 19, row.value, color, Align::Right, false, listWidth * 0.4F);
    }
    ScrollRule(at.listX - 8, at.listTop, static_cast<float>(at.visible) * pitch, first, at.visible, count, ink);

    float infoTop = at.listTop + 4;
    input.hint = ScreenHints(hints, ink, armed);
    // LUM_SelectionIcon above the info rect.
    if (screen.icon) {
        constexpr float kIcon = 230;
        const float ix = at.rx + (at.rw - kIcon) / 2, iy = at.listTop;
        kit::Canvas()->AddImage(screen.icon, At(ix, iy), At(ix + kIcon, iy + kIcon), {0, 0}, {1, 1}, ink);
        infoTop = std::max(infoTop, iy + kIcon + 10);
    }
    InfoBox(at, infoTop, screen.description, screen.status, ink);

    if (!armed) return {};
    input.accept = input.accept || nav.accept;
    input.cancel = nav.cancel;
    input.dx = nav.dx;
    input.next = keybinds::ImPressed("choiceNextKey");
    return input;
}

AllocateInput DrawAllocate(const AllocateScreen& screen, int& selected, bool armed)
{
    using namespace fnv;
    const ImU32 ink = fusionui::fo76::theme::MenuInk();
    frames::MenuPlate(screen.title);
    const auto at = PageLayout(screen.title, ink);

    const auto nav = kit::ReadNav();
    const int count = static_cast<int>(screen.rows.size());
    selected = messagebox::Move(selected, nav.dy + (armed ? Wheel() : 0), count);
    const int first = messagebox::FirstVisible(selected, count, at.visible);
    AllocateInput input;
    // LUM_SkillTemplate: name at 15, the decrease arrow at 245, the value centred at 340 and the increase arrow at 370 of
    // the list's 470; each arrow shows only while it can be used.
    const auto arrow = [&](float ax, float ay, bool right, ImU32 color) {
        constexpr float size = 14;
        if (right) kit::Canvas()->AddTriangleFilled(At(ax, ay), At(ax, ay + size), At(ax + size * 0.8F, ay + size / 2), color);
        else kit::Canvas()->AddTriangleFilled(At(ax + size * 0.8F, ay), At(ax + size * 0.8F, ay + size), At(ax, ay + size / 2), color);
    };
    float y = at.listTop;
    for (int i = first; i < count && i < first + at.visible; ++i, y += pitch) {
        const auto& row = screen.rows[static_cast<std::size_t>(i)];
        const Rect box{at.listX, y, listWidth, pitch - 3};
        const float minusX = box.x + listWidth * 245 / 470, valueX = box.x + listWidth * 340 / 470, plusX = box.x + listWidth * 370 / 470;
        const Rect minus{minusX - 6, y, 26, pitch - 3}, plus{plusX - 6, y, 26, pitch - 3};
        if (Hover(box) && MouseMoved()) selected = i;
        if (armed && row.canRemove && Click(minus)) {
            selected = i;
            input.row = i;
            input.delta = -1;
        }
        if (armed && row.canAdd && Click(plus)) {
            selected = i;
            input.row = i;
            input.delta = 1;
        }
        if (i == selected) Highlight(box, ink);
        const auto color = i == selected ? OnHighlight(ink) : ink;
        if (row.tagged) Box(box.x + 10, y + (pitch - 3 - 12) / 2, 12, 12, color);
        const float textY = TextTop(box.y, box.height, 19, false);
        Text(box.x + 32, textY, 19, row.label, color, Align::Left, false, minusX - box.x - 40);
        if (row.canRemove) arrow(minusX, y + 8, false, Fade(color, Hover(minus) ? 1.0F : 0.8F));
        if (row.canAdd) arrow(plusX, y + 8, true, Fade(color, Hover(plus) ? 1.0F : 0.8F));
        Text(valueX, TextTop(box.y, box.height, 19), 19, std::to_string(row.value), color, Align::Center, true, 60);
    }
    ScrollRule(at.listX - 8, at.listTop, static_cast<float>(at.visible) * pitch, first, at.visible, count, ink);

    const auto reset = fusionhud::i18n::Text("$FusionHUD_Reset", "Reset"), close = fusionhud::i18n::Text("$FusionHUD_Close", "Close");
    const auto resetKey = keybinds::KeyName("choiceResetKey"), nextKey = keybinds::KeyName("choiceNextKey");
    const std::array<Hint, 3> hints{{
        {keybinds::Pad("choiceResetKey"), resetKey.c_str(), reset.c_str(), screen.canReset},
        {keybinds::Pad("choiceNextKey"), nextKey.c_str(), screen.continueLabel.c_str(), screen.canContinue},
        {FUSIONUI_PAD_B, "Tab", close.c_str()},
    }};
    const int hint = ScreenHints(hints, ink, armed);
    InfoBox(at, at.listTop + 4, screen.description, screen.status, ink);

    if (!armed) return {};
    if (selected >= 0 && selected < count && nav.dx != 0) {
        const auto& row = screen.rows[static_cast<std::size_t>(selected)];
        if ((nav.dx > 0 && row.canAdd) || (nav.dx < 0 && row.canRemove)) {
            input.row = selected;
            input.delta = nav.dx > 0 ? 1 : -1;
        }
    }
    input.next = screen.canContinue && (hint == 1 || nav.accept || keybinds::ImPressed("choiceNextKey"));
    input.cancel = hint == 2 || nav.cancel;
    input.reset = screen.canReset && (hint == 0 || keybinds::ImPressed("choiceResetKey"));
    return input;
}
}
