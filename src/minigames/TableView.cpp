#include "minigames/TableView.h"
#include "minigames/TableKit.h"
#include "legends/B21LegendsMinigamesAPI.h"
#include "fusionui/fo76/Theme.h"
#include "hud/Keybinds.h"
#include "hud/UiText.h"

#include <format>
#include <random>
#include <vector>

namespace fusionhud::minigames::view {
using namespace menuparts;
using fusionui::fo4::Hint;

namespace {
using Json = nlohmann::json;
namespace keybinds = fusionhud::keybinds;

// A hint for a rebindable action; `key` is its key's name and must outlive the hint.
Hint Bound(const char* id, const std::string& key, const char* label, bool enabled = true) { return {keybinds::Pad(id), key.c_str(), label, enabled}; }

table::CardFace Face(const Json& card)
{
    return {card.value("s", 0), card.value("r", 0), card.value("face", std::string{}), card.value("back", std::string{})};
}

std::string Str(const Json& s, const char* key) { return s.value(key, std::string{}); }
int Int(const Json& s, const char* key) { return s.value(key, 0); }

std::string CardName(const Json& card)
{
    const int rank = card.value("r", 0), suit = card.value("s", 0);
    if (rank == 15 || suit == 5) return fusionhud::i18n::Text("$FusionHUD_Joker", "Joker");
    std::string name;
    switch (rank) {
    case 1: name = fusionhud::i18n::Text("$FusionHUD_Ace", "Ace"); break;
    case 12: name = fusionhud::i18n::Text("$FusionHUD_Jack", "Jack"); break;
    case 13: name = fusionhud::i18n::Text("$FusionHUD_Queen", "Queen"); break;
    case 14: name = fusionhud::i18n::Text("$FusionHUD_King", "King"); break;
    default: if (rank >= 2 && rank <= 10) name = std::to_string(rank); break;
    }
    const auto suitName = table::SuitName(suit);
    return std::vformat(fusionhud::i18n::Text("$FusionHUD_CardOfSuit", "{} of {}"), std::make_format_args(name, suitName));
}

Intent Act(int action, int a = 0, int b = 0, int c = 0, int d = 0) { return {action, a, b, c, d}; }

// The title, info box, name plate and hint bar every table has; returns the hint clicked. A table has no main box for
// frames::TitledPanel, so its title takes that spec (size, bold, capitals, gold) above the cards.
int Frame(const Json& s, std::span<const Hint> hints, std::vector<table::InfoRow> rows)
{
    const auto ink = fusionui::fo76::theme::MenuInk();
    frames::MenuPlate(Str(s, "title"));
    const float size = Classic() ? 26.0F : 24.0F;
    const auto title = FamilyNow() == Family::Fallout76 ? fusionui::fo76::theme::Hud(fusionui::fo76::theme::Gold) : ink;
    Text(Width() / 2, TextTop(14, 40, size), size, Caption(Str(s, "title")), title, Align::Center, true, Width() - 96);
    if (!rows.empty()) table::InfoBox(30, 640, rows, ink);
    return ScreenHints(hints, ink);
}

std::vector<table::InfoRow> CasinoRows(const Json& s)
{
    std::vector<table::InfoRow> rows{{fusionhud::i18n::Text("$FusionHUD_Bet", "Bet"), std::to_string(Int(s, "bet"))}, {Str(s, "currency").empty() ? fusionhud::i18n::Text("$FusionHUD_Chips", "Chips") : Str(s, "currency"), std::to_string(s.value("bankroll", 0LL))}};
    if (s.value("maxWinnings", 0LL) > 0) rows.push_back({fusionhud::i18n::Text("$FusionHUD_Winnings", "Winnings"), std::format("{} / {}", s.value("winnings", 0LL), s.value("maxWinnings", 0LL))});
    return rows;
}

void Notice(State& state, float dt)
{
    if (state.notice.empty()) return;
    state.noticeAge += dt;
    if (state.noticeAge > 2.5F) state.notice.clear();
    else Text(Width() / 2, 600, 18, state.notice, fusionui::fo76::theme::MenuInk(), Align::Center, true);
}

Intent Message(const Json& s, bool armed)
{
    const auto ink = fusionui::fo76::theme::MenuInk();
    const float w = 560, x = Width() / 2 - w / 2;
    frames::Panel(x, 250, w, 180, ink, true);
    Wrapped(Width() / 2, 280, 19, w - 48, Str(s, "message"), ink, false, Align::Center);
    const auto leave = fusionhud::i18n::Text("$FusionHUD_Leave", "Leave");
    const std::array<Hint, 1> hints{{{FUSIONUI_PAD_A, "Enter", leave.c_str()}}};
    const int hint = Frame(s, hints, {});
    const auto nav = kit::ReadNav();
    if (armed && (hint == 0 || nav.accept || nav.cancel)) return {.leave = true};
    return {};
}

int BetStep(const fusionui::fo4::Nav& nav) { return nav.dx + (nav.dy < 0 ? 10 : nav.dy > 0 ? -10 : 0); }

Intent Blackjack(const Json& s, bool armed)
{
    const auto ink = fusionui::fo76::theme::MenuInk();
    const float cx = Width() / 2, cardW = 84;
    const bool playing = Str(s, "round") == "playing";
    const auto& dealer = s.value("dealer", Json::array());
    float x = cx - (static_cast<float>(dealer.size()) * (cardW + 10)) / 2;
    const int dealerTotal = Int(s, "dealerTotal");
    Text(cx, 70, 20, dealer.empty() ? fusionhud::i18n::Text("$FusionHUD_Dealer", "Dealer") : std::vformat(fusionhud::i18n::Text("$FusionHUD_DealerTotal", "Dealer: {}"), std::make_format_args(dealerTotal)), ink, Align::Center, true);
    for (const auto& card : dealer) {
        table::Card(x, 100, cardW, Face(card), card.value("hidden", false) ? table::CardLook::Back : table::CardLook::Face);
        x += cardW + 10;
    }
    const auto& hands = s.value("hands", Json::array());
    const float handW = 330;
    float hx = cx - static_cast<float>(hands.size()) * handW / 2;
    for (std::size_t i = 0; i < hands.size(); ++i, hx += handW) {
        const auto& hand = hands[i];
        const bool active = playing && static_cast<int>(i) == Int(s, "active");
        const auto& cards = hand.value("cards", Json::array());
        float cardX = hx + handW / 2 - (static_cast<float>(cards.size()) * 40 + cardW - 40) / 2;
        for (const auto& card : cards) {
            table::Card(cardX, 330, cardW, Face(card), table::CardLook::Face, false);
            cardX += 40;
        }
        std::string line = std::format("{}", Int(hand, "total"));
        const int result = Int(hand, "result"), lost = -result;
        if (!playing && result != 0) line += "   " + (result > 0 ? std::vformat(fusionhud::i18n::Text("$FusionHUD_WonN", "Won {}"), std::make_format_args(result)) : std::vformat(fusionhud::i18n::Text("$FusionHUD_LostN", "Lost {}"), std::make_format_args(lost)));
        else if (!playing && !cards.empty()) line += "   " + fusionhud::i18n::Text("$FusionHUD_Push", "Push");
        Text(hx + handW / 2, 300, 20, line, ink, Align::Center, true);
        if (active) Line(hx + 40, 470, hx + handW - 40, 470, ink, 2);
        table::Chips(hx + handW / 2, 520, Int(hand, "bet"), ink);
    }
    if (Str(s, "phase") == "over") return Message(s, armed);
    const auto nav = kit::ReadNav();
    const auto leave = fusionhud::i18n::Text("$FusionHUD_Leave", "Leave");
    if (!playing) {
        const auto deal = fusionhud::i18n::Text("$FusionHUD_Deal", "Deal"), bet = fusionhud::i18n::Text("$FusionHUD_BetMinusPlus", "Bet - / +");
        const std::array<Hint, 3> hints{{{FUSIONUI_PAD_A, "Enter", deal.c_str()}, {FUSIONUI_PAD_DPAD_LEFT, "A / D", bet.c_str()}, {FUSIONUI_PAD_B, "Tab", leave.c_str()}}};
        const int hint = Frame(s, hints, CasinoRows(s));
        if (!armed) return {};
        if (hint == 2 || nav.cancel) return {.leave = true};
        if (hint == 0 || nav.accept) return Act(B21LOTW_MG_ACT_DEAL);
        if (const int step = BetStep(nav)) return Act(B21LOTW_MG_ACT_BET, Int(s, "bet") + step);
        return {};
    }
    const auto hit = fusionhud::i18n::Text("$FusionHUD_Hit", "Hit"), stand = fusionhud::i18n::Text("$FusionHUD_Stand", "Stand");
    const auto doubleDown = fusionhud::i18n::Text("$FusionHUD_Double", "Double"), split = fusionhud::i18n::Text("$FusionHUD_Split", "Split");
    const auto standKey = keybinds::KeyName("tableStandKey"), doubleKey = keybinds::KeyName("tableDoubleKey"), splitKey = keybinds::KeyName("tableSplitKey");
    const std::array<Hint, 5> hints{{{FUSIONUI_PAD_A, "Enter", hit.c_str()},
                                     Bound("tableStandKey", standKey, stand.c_str()),
                                     Bound("tableDoubleKey", doubleKey, doubleDown.c_str(), s.value("canDouble", false)),
                                     Bound("tableSplitKey", splitKey, split.c_str(), s.value("canSplit", false)),
                                     {FUSIONUI_PAD_B, "Tab", leave.c_str()}}};
    const int hint = Frame(s, hints, CasinoRows(s));
    if (!armed) return {};
    if (hint == 4 || nav.cancel) return {.leave = true};
    if (hint == 0 || nav.accept) return Act(B21LOTW_MG_ACT_HIT);
    if (hint == 1 || keybinds::ImPressed("tableStandKey")) return Act(B21LOTW_MG_ACT_STAND);
    if (hint == 2 || keybinds::ImPressed("tableDoubleKey")) return Act(B21LOTW_MG_ACT_DOUBLE);
    if (hint == 3 || keybinds::ImPressed("tableSplitKey")) return Act(B21LOTW_MG_ACT_SPLIT);
    return {};
}

struct Spot {
    int kind{}, number{};
    Rect box;
    std::string label;
    bool red{};
};

bool IsRed(int n)
{
    constexpr std::array<int, 18> red{1, 3, 5, 7, 9, 12, 14, 16, 18, 19, 21, 23, 25, 27, 30, 32, 34, 36};
    return std::ranges::find(red, n) != red.end();
}

std::vector<Spot> Board()
{
    constexpr float cw = 56, ch = 52, top = 120;
    const float left = Width() / 2 - cw * 6.5F;
    std::vector<Spot> spots;
    spots.push_back({0, 0, {left - cw, top, cw, ch * 1.5F}, "0"});
    spots.push_back({0, 37, {left - cw, top + ch * 1.5F, cw, ch * 1.5F}, "00"});
    for (int column = 0; column < 12; ++column)
        for (int row = 0; row < 3; ++row) {
            const int n = column * 3 + (3 - row);
            spots.push_back({0, n, {left + cw * static_cast<float>(column), top + ch * static_cast<float>(row), cw, ch}, std::to_string(n), IsRed(n)});
        }
    for (int row = 0; row < 3; ++row) spots.push_back({8, 3 - row, {left + cw * 12, top + ch * static_cast<float>(row), cw, ch}, "2:1"});
    for (int dozen = 0; dozen < 3; ++dozen)
        spots.push_back({7, dozen + 1, {left + cw * 4 * static_cast<float>(dozen), top + ch * 3, cw * 4, ch},
                         dozen == 0 ? fusionhud::i18n::Text("$FusionHUD_FirstDozen", "1st 12") : dozen == 1 ? fusionhud::i18n::Text("$FusionHUD_SecondDozen", "2nd 12") : fusionhud::i18n::Text("$FusionHUD_ThirdDozen", "3rd 12")});
    const std::array<std::pair<int, std::string>, 6> outside{{{5, "1-18"}, {4, fusionhud::i18n::Text("$FusionHUD_Even", "Even")}, {1, fusionhud::i18n::Text("$FusionHUD_Red", "Red")},
                                                              {2, fusionhud::i18n::Text("$FusionHUD_Black", "Black")}, {3, fusionhud::i18n::Text("$FusionHUD_Odd", "Odd")}, {6, "19-36"}}};
    for (std::size_t i = 0; i < outside.size(); ++i)
        spots.push_back({outside[i].first, 0, {left + cw * 2 * static_cast<float>(i), top + ch * 4, cw * 2, ch}, outside[i].second});
    return spots;
}

int Step(const std::vector<Spot>& spots, int from, int dx, int dy)
{
    const auto centre = [](const Rect& r) { return ImVec2{r.x + r.width / 2, r.y + r.height / 2}; };
    const auto at = centre(spots[static_cast<std::size_t>(from)].box);
    int best = from;
    float bestScore = 1e9F;
    for (int i = 0; i < static_cast<int>(spots.size()); ++i) {
        const auto c = centre(spots[static_cast<std::size_t>(i)].box);
        const float along = (c.x - at.x) * static_cast<float>(dx) + (c.y - at.y) * static_cast<float>(dy);
        const float across = std::abs((c.x - at.x) * static_cast<float>(dy) - (c.y - at.y) * static_cast<float>(dx));
        if (i == from || along <= 1) continue;
        if (const float score = along + across * 2; score < bestScore) {
            bestScore = score;
            best = i;
        }
    }
    return best;
}

Intent Roulette(const Json& s, State& state, bool armed)
{
    const auto ink = fusionui::fo76::theme::MenuInk();
    const auto spots = Board();
    state.spot = std::clamp(state.spot, 0, static_cast<int>(spots.size()) - 1);
    int clicked = -1;
    for (int i = 0; i < static_cast<int>(spots.size()); ++i) {
        const auto& spot = spots[static_cast<std::size_t>(i)];
        const auto& b = spot.box;
        if (spot.kind == 0 && (spot.number == 0 || spot.number == 37)) Box(b.x, b.y, b.width, b.height, IM_COL32(20, 90, 40, 200));
        else if (spot.kind == 0) Box(b.x, b.y, b.width, b.height, spot.red ? IM_COL32(150, 25, 25, 200) : IM_COL32(15, 15, 15, 200));
        else if (spot.kind == 1) Box(b.x, b.y, b.width, b.height, IM_COL32(150, 25, 25, 160));
        else if (spot.kind == 2) Box(b.x, b.y, b.width, b.height, IM_COL32(15, 15, 15, 200));
        kit::Canvas()->AddRect(At(b.x, b.y), At(b.x + b.width, b.y + b.height), Fade(ink, 0.7F), 0, 0, Px(1));
        Text(b.x + b.width / 2, TextTop(b.y, b.height, 18), 18, spot.label, ink, Align::Center, true);
        if (Hover(b)) {
            if (ImGui::GetIO().MouseDelta.x != 0 || ImGui::GetIO().MouseDelta.y != 0) state.spot = i;
            if (Click(b)) clicked = i;
        }
        if (i == state.spot) kit::Canvas()->AddRect(At(b.x - 2, b.y - 2), At(b.x + b.width + 2, b.y + b.height + 2), ink, 0, 0, Px(3));
    }
    for (const auto& bet : s.value("bets", Json::array()))
        for (const auto& spot : spots)
            if (spot.kind == Int(bet, "kind") && (spot.number == Int(bet, "number") || (spot.kind >= 1 && spot.kind <= 6)))
                table::Chips(spot.box.x + spot.box.width - 18, spot.box.y + spot.box.height - 12, Int(bet, "amount"), ink);
    if (const int pocket = s.value("pocket", -1); pocket >= 0 && s.value("spun", false)) {
        const auto label = pocket == 37 ? std::string("00") : std::to_string(pocket);
        const auto colour = pocket == 0 || pocket == 37 ? fusionhud::i18n::Text("$FusionHUD_Green", "Green") : (IsRed(pocket) ? fusionhud::i18n::Text("$FusionHUD_Red", "Red") : fusionhud::i18n::Text("$FusionHUD_Black", "Black"));
        const int net = Int(s, "net"), loss = -net;
        Text(Width() / 2, 420, 30, std::format("{} {}", label, colour), ink, Align::Center, true);
        Text(Width() / 2, 460, 20, net > 0 ? std::vformat(fusionhud::i18n::Text("$FusionHUD_YouWinN", "You win {}"), std::make_format_args(net)) : net < 0 ? std::vformat(fusionhud::i18n::Text("$FusionHUD_YouLoseN", "You lose {}"), std::make_format_args(loss)) : fusionhud::i18n::Text("$FusionHUD_Even", "Even"), ink, Align::Center, true);
    }
    if (Str(s, "phase") == "over") return Message(s, armed);
    const auto place = fusionhud::i18n::Text("$FusionHUD_PlaceBet", "Place Bet"), spin = fusionhud::i18n::Text("$FusionHUD_Spin", "Spin");
    const auto clear = fusionhud::i18n::Text("$FusionHUD_ClearBets", "Clear"), bet = fusionhud::i18n::Text("$FusionHUD_BetMinusPlus", "Bet - / +");
    const auto leave = fusionhud::i18n::Text("$FusionHUD_Leave", "Leave");
    const auto spinKey = keybinds::KeyName("tableSpinKey"), clearKey = keybinds::KeyName("tableClearBetsKey");
    const auto betKeys = std::format("{} / {}", keybinds::KeyName("tableBetDownKey"), keybinds::KeyName("tableBetUpKey"));
    const std::array<Hint, 5> hints{{{FUSIONUI_PAD_A, "Enter", place.c_str()},
                                     Bound("tableSpinKey", spinKey, spin.c_str(), !s.value("bets", Json::array()).empty() && !s.value("spun", false)),
                                     Bound("tableClearBetsKey", clearKey, clear.c_str()),
                                     Bound("tableBetDownKey", betKeys, bet.c_str()),
                                     {FUSIONUI_PAD_B, "Tab", leave.c_str()}}};
    const int hint = Frame(s, hints, CasinoRows(s));
    const auto nav = kit::ReadNav();
    if (nav.dx != 0 || nav.dy != 0) state.spot = Step(spots, state.spot, nav.dx, nav.dy);
    if (!armed) return {};
    if (hint == 4 || nav.cancel) return {.leave = true};
    const auto& spot = spots[static_cast<std::size_t>(clicked >= 0 ? clicked : state.spot)];
    if (clicked >= 0 || hint == 0 || nav.accept) return Act(B21LOTW_MG_ACT_PLACE, spot.kind, spot.number);
    if (hint == 1 || keybinds::ImPressed("tableSpinKey")) return Act(B21LOTW_MG_ACT_SPIN);
    if (hint == 2 || keybinds::ImPressed("tableClearBetsKey")) return Act(B21LOTW_MG_ACT_CLEAR);
    if (keybinds::ImPressed("tableBetDownKey")) return Act(B21LOTW_MG_ACT_BET, Int(s, "bet") - 1);
    if (keybinds::ImPressed("tableBetUpKey")) return Act(B21LOTW_MG_ACT_BET, Int(s, "bet") + 1);
    return {};
}

// A reel symbol in words, for a conversion whose symbol pictures are missing.
std::string SymbolName(int symbol)
{
    switch (symbol) {
    case 0: return fusionhud::i18n::Text("$FusionHUD_SlotsBell", "Bell");
    case 1: return fusionhud::i18n::Text("$FusionHUD_SlotsBar", "Bar");
    case 2: return "7";
    case 3: return fusionhud::i18n::Text("$FusionHUD_SlotsLemon", "Lemon");
    case 4: return fusionhud::i18n::Text("$FusionHUD_SlotsGrapes", "Grapes");
    case 5: return fusionhud::i18n::Text("$FusionHUD_SlotsOrange", "Orange");
    default: return fusionhud::i18n::Text("$FusionHUD_SlotsCherry", "Cherry");
    }
}

Intent Slots(const Json& s, State& state, float dt, bool armed)
{
    const auto ink = fusionui::fo76::theme::MenuInk();
    const auto symbols = s.value("symbols", Json::array());
    const auto reel = s.value("reel", std::vector<int>{});
    const auto stops = s.value("stops", std::array<std::size_t, 3>{});
    if (stops != state.shownStops) {
        state.shownStops = stops;
        state.spin = 1.2F;
    }
    state.spin = std::max(0.0F, state.spin - dt);
    const float cellW = 190, cellH = 95, left = Width() / 2 - cellW * 1.5F - 20, top = 150;
    static std::mt19937 shuffle{7};
    for (int column = 0; column < 3; ++column) {
        const float x = left + static_cast<float>(column) * (cellW + 20);
        frames::Panel(x, top, cellW, cellH * 3, ink, true);
        // A reel stops left to right; the spinning ones show random stops.
        const bool spinning = state.spin > 0.4F * static_cast<float>(2 - column);
        for (int row = -1; row <= 1; ++row) {
            if (reel.empty()) break;
            const auto size = reel.size();
            const auto at = spinning ? shuffle() % size : (stops[static_cast<std::size_t>(column)] + size + static_cast<std::size_t>(row + static_cast<int>(size))) % size;
            const int symbol = reel[at];
            const float y = top + cellH * static_cast<float>(row + 1);
            if (symbol < 0 || symbol >= static_cast<int>(symbols.size())) {
                Line(x + 20, y + cellH / 2, x + cellW - 20, y + cellH / 2, Fade(ink, 0.5F), 2);
                continue;
            }
            const auto image = table::Image(symbols[static_cast<std::size_t>(symbol)].get<std::string>());
            if (image) kit::Canvas()->AddImage(image, At(x + 5, y + 2), At(x + cellW - 5, y + cellH - 2), {0, 0}, {1, 1}, IM_COL32(255, 255, 255, row == 0 ? 255 : 110));
            else Text(x + cellW / 2, TextTop(y, cellH, 26), 26, SymbolName(symbol), Fade(ink, row == 0 ? 1.0F : 0.4F), Align::Center, true);
        }
    }
    Line(left - 10, top + cellH * 1.5F, left + cellW * 3 + 50, top + cellH * 1.5F, ink, 2);
    // The pay table (Fallout wiki, Slot Machine (Fallout: New Vegas)).
    const std::array<std::pair<std::string, int>, 9> pays{{{fusionhud::i18n::Text("$FusionHUD_SlotsCherry", "Cherry"), 2},
                                                           {fusionhud::i18n::Text("$FusionHUD_Slots2Cherries", "2 Cherries"), 5},
                                                           {fusionhud::i18n::Text("$FusionHUD_Slots3Cherries", "3 Cherries"), 10},
                                                           {fusionhud::i18n::Text("$FusionHUD_Slots3Bells", "3 Bells"), 10},
                                                           {fusionhud::i18n::Text("$FusionHUD_Slots3Bars", "3 Bars"), 20},
                                                           {fusionhud::i18n::Text("$FusionHUD_Slots3Sevens", "3 Sevens"), 30},
                                                           {fusionhud::i18n::Text("$FusionHUD_Slots3Lemons", "3 Lemons"), 40},
                                                           {fusionhud::i18n::Text("$FusionHUD_Slots3Grapes", "3 Grapes"), 60},
                                                           {fusionhud::i18n::Text("$FusionHUD_Slots3Oranges", "3 Oranges"), 100}}};
    const float px = left + cellW * 3 + 80;
    float py = top;
    for (const auto& [label, pay] : pays) {
        Text(px, py, 16, label, ink, Align::Left, false);
        Text(px + 170, py, 16, std::format("x{}", pay), ink, Align::Right, false);
        py += 24;
    }
    if (state.spin <= 0 && s.value("stops", Json::array()).size() == 3 && s.contains("net") && state.lastAction == B21LOTW_MG_ACT_SPIN) {
        const int multiplier = Int(s, "multiplier"), won = Int(s, "net") + Int(s, "bet");
        Text(Width() / 2, top + cellH * 3 + 30, 22, multiplier > 0 ? std::vformat(fusionhud::i18n::Text("$FusionHUD_SlotsWinner", "Winner! {} chips"), std::make_format_args(won)) : fusionhud::i18n::Text("$FusionHUD_NoWin", "No win"), ink, Align::Center, true);
    }
    if (Str(s, "phase") == "over") return Message(s, armed);
    const auto spin = fusionhud::i18n::Text("$FusionHUD_Spin", "Spin"), bet = fusionhud::i18n::Text("$FusionHUD_BetMinusPlus", "Bet - / +");
    const auto leave = fusionhud::i18n::Text("$FusionHUD_Leave", "Leave");
    const std::array<Hint, 3> hints{{{FUSIONUI_PAD_A, "Enter", spin.c_str(), state.spin <= 0}, {FUSIONUI_PAD_DPAD_LEFT, "A / D", bet.c_str()}, {FUSIONUI_PAD_B, "Tab", leave.c_str()}}};
    const int hint = Frame(s, hints, CasinoRows(s));
    const auto nav = kit::ReadNav();
    if (!armed) return {};
    if (hint == 2 || nav.cancel) return {.leave = true};
    if ((hint == 0 || nav.accept) && state.spin <= 0) return Act(B21LOTW_MG_ACT_SPIN);
    if (const int step = BetStep(nav)) return Act(B21LOTW_MG_ACT_BET, Int(s, "bet") + step);
    return {};
}

Intent CaravanWager(const Json& s, State& state, bool armed)
{
    const auto ink = fusionui::fo76::theme::MenuInk();
    const auto& rows = s.value("collection", Json::array());
    const float x = Width() / 2 - 420, top = 70, w = 470, pitch = 26;
    constexpr int kVisible = 15;
    frames::Panel(x, top, w, pitch * kVisible + 60, ink, true);
    const int deckSize = Int(s, "deckSize"), minDeck = Int(s, "minDeck");
    Text(x + w / 2, top + 10, 20, std::vformat(fusionhud::i18n::Text("$FusionHUD_CaravanDeckSize", "Your deck: {} cards (at least {})"), std::make_format_args(deckSize, minDeck)), ink, Align::Center, true, w - 24);
    const auto nav = kit::ReadNav();
    const int count = static_cast<int>(rows.size());
    state.row = count == 0 ? 0 : std::clamp(state.row + nav.dy, 0, count - 1);
    const int first = std::clamp(state.row - kVisible / 2, 0, std::max(0, count - kVisible));
    int clicked = -1;
    for (int i = first; i < count && i < first + kVisible; ++i) {
        const auto& row = rows[static_cast<std::size_t>(i)];
        const Rect box{x + 16, top + 44 + pitch * static_cast<float>(i - first), w - 32, pitch - 2};
        if (Hover(box) && Click(box)) clicked = i;
        if (i == state.row) Highlight(box, ink);
        const auto color = Fade(i == state.row ? OnHighlight(ink) : ink, row.value("in", true) ? 1.0F : 0.4F);
        const float textY = TextTop(box.y, box.height, 16, false);
        Text(box.x + 8, textY, 16, std::format("{} {}", row.value("in", true) ? "[x]" : "[ ]", CardName(row.at("card"))), color, Align::Left, false);
        Text(box.x + box.width - 8, textY, 16, std::format("x{}", Int(row, "count")), color, Align::Right, false);
    }
    if (count == 0)
        Wrapped(x + 24, top + 60, 17, w - 48,
                fusionhud::i18n::Text("$FusionHUD_CaravanNoCards", "You have no Caravan cards. Cards are found across the Mojave and sold by merchants."), ink,
                false, Align::Left);
    if (state.row < count) {
        const auto& card = rows[static_cast<std::size_t>(state.row)].at("card");
        table::Card(x + w + 40, top + 40, 150, Face(card));
    }
    const auto opponent = Str(s, "opponent");
    const int bet = Int(s, "bet"), maxBet = Int(s, "maxBet");
    Text(x + w + 40, top + 280, 20, std::vformat(fusionhud::i18n::Text("$FusionHUD_CaravanOpponent", "Opponent: {}"), std::make_format_args(opponent)), ink, Align::Left, true);
    Text(x + w + 40, top + 310, 20, std::vformat(fusionhud::i18n::Text("$FusionHUD_CaravanWager", "Wager: {} caps (max {})"), std::make_format_args(bet, maxBet)), ink, Align::Left, true);
    const bool ready = Int(s, "deckSize") >= Int(s, "minDeck");
    const auto inOut = fusionhud::i18n::Text("$FusionHUD_InOut", "In / Out"), play = fusionhud::i18n::Text("$FusionHUD_Play", "Play");
    const auto wager = fusionhud::i18n::Text("$FusionHUD_WagerMinusPlus", "Wager - / +"), leave = fusionhud::i18n::Text("$FusionHUD_Leave", "Leave");
    const auto playKey = keybinds::KeyName("tablePlayKey");
    const std::array<Hint, 4> hints{{{FUSIONUI_PAD_A, "Enter", inOut.c_str()}, Bound("tablePlayKey", playKey, play.c_str(), ready), {FUSIONUI_PAD_DPAD_LEFT, "A / D", wager.c_str()}, {FUSIONUI_PAD_B, "Tab", leave.c_str()}}};
    const int hint = Frame(s, hints, {{fusionhud::i18n::Text("$FusionHUD_Caps", "Caps"), std::to_string(s.value("bankroll", 0LL))}});
    if (!armed) return {};
    if (hint == 3 || nav.cancel) return {.leave = true};
    if (clicked >= 0) state.row = clicked;
    if ((clicked >= 0 || hint == 0 || nav.accept) && state.row < count)
        return Act(B21LOTW_MG_ACT_DECK, state.row, rows[static_cast<std::size_t>(state.row)].value("in", true) ? 0 : 1);
    if ((hint == 1 || keybinds::ImPressed("tablePlayKey")) && ready) return Act(B21LOTW_MG_ACT_DEAL);
    if (nav.dx != 0) return Act(B21LOTW_MG_ACT_BET, Int(s, "bet") + nav.dx * std::max(1, Int(s, "maxBet") / 20));
    return {};
}

struct Target {
    int caravan{}, card{-1};
};

Intent CaravanGame(const Json& s, State& state, bool armed)
{
    const auto ink = fusionui::fo76::theme::MenuInk();
    const float cx = Width() / 2, cardW = 58, step = 19, columnGap = 210;
    const auto& caravans = s.value("caravans", Json::array());
    const auto& values = s.value("values", Json::array());
    const auto& pairs = s.value("pairs", Json::array());
    const auto& hand = s.value("hand", Json::array());
    const bool myTurn = Int(s, "turn") == 0 && Int(s, "winner") < 0;
    const int handCount = static_cast<int>(hand.size());
    state.hand = handCount == 0 ? 0 : std::clamp(state.hand, 0, handCount - 1);
    const bool faceCard = state.hand < handCount && hand[static_cast<std::size_t>(state.hand)].value("r", 0) > 10;

    std::vector<Target> targets;
    if (state.pick == State::Pick::Disband || (state.pick == State::Pick::Play && !faceCard)) {
        for (int c = 0; c < 3; ++c) targets.push_back({c});
    } else if (state.pick == State::Pick::Play) {
        for (int c : {3, 4, 5, 0, 1, 2})
            for (int i = 0; c < static_cast<int>(caravans.size()) && i < static_cast<int>(caravans[static_cast<std::size_t>(c)].size()); ++i) targets.push_back({c, i});
    }
    state.target = targets.empty() ? 0 : std::clamp(state.target, 0, static_cast<int>(targets.size()) - 1);
    const Target* chosen = targets.empty() || state.pick == State::Pick::Hand ? nullptr : &targets[static_cast<std::size_t>(state.target)];

    int clickedTarget = -1;
    for (int c = 0; c < 6 && c < static_cast<int>(caravans.size()); ++c) {
        const bool mine = c < 3;
        const float x = cx + static_cast<float>(c % 3 - 1) * columnGap - cardW / 2, top = mine ? 340.0F : 92.0F;
        const int value = c < static_cast<int>(values.size()) ? values[static_cast<std::size_t>(c)].get<int>() : 0;
        const bool sold = value >= 21 && value <= 26;
        Text(x + cardW / 2, mine ? 312.0F : 66.0F, 18,
             std::format("{}{}", value, sold ? "  " + fusionhud::i18n::Text("$FusionHUD_CaravanSold", "SOLD") : value > 26 ? "  " + fusionhud::i18n::Text("$FusionHUD_CaravanOver", "OVER") : std::string{}), ink,
             Align::Center, true);
        const auto& column = caravans[static_cast<std::size_t>(c)];
        if (column.empty()) kit::Canvas()->AddRect(At(x, top), At(x + cardW, top + table::CardHeight(cardW)), Fade(ink, 0.35F), Px(3), 0, Px(1));
        const bool columnChosen = chosen && chosen->caravan == c && chosen->card < 0;
        if (columnChosen) kit::Canvas()->AddRect(At(x - 4, top - 4), At(x + cardW + 4, top + table::CardHeight(cardW) + step * static_cast<float>(column.size()) + 4), ink, Px(4), 0, Px(2.5F));
        for (int i = 0; i < static_cast<int>(column.size()); ++i) {
            const auto& placed = column[static_cast<std::size_t>(i)];
            const float y = top + step * static_cast<float>(i);
            const bool cardChosen = chosen && chosen->caravan == c && chosen->card == i;
            table::Card(x, y, cardW, Face(placed.at("card")), table::CardLook::Face, cardChosen);
            float fx = x + 16;
            for (const auto& face : placed.value("faces", Json::array())) {
                table::Card(fx, y + 6, cardW * 0.8F, Face(face));
                fx += 14;
            }
            const Rect box{x, y, cardW, i + 1 == static_cast<int>(column.size()) ? table::CardHeight(cardW) : step};
            if (state.pick == State::Pick::Play && faceCard && Hover(box) && Click(box))
                for (int t = 0; t < static_cast<int>(targets.size()); ++t)
                    if (targets[static_cast<std::size_t>(t)].caravan == c && targets[static_cast<std::size_t>(t)].card == i) clickedTarget = t;
        }
        const Rect area{x, top, cardW, table::CardHeight(cardW) + step * static_cast<float>(column.size())};
        if (mine && state.pick != State::Pick::Hand && (state.pick == State::Pick::Disband || !faceCard) && Hover(area) && Click(area)) clickedTarget = c;
        if (c < 3 && c < static_cast<int>(pairs.size()) && pairs[static_cast<std::size_t>(c)].get<int>() >= 0)
            Text(x + cardW / 2, 290, 15, pairs[static_cast<std::size_t>(c)].get<int>() == 0 ? fusionhud::i18n::Text("$FusionHUD_CaravanYouWinPair", "You win this pair") : fusionhud::i18n::Text("$FusionHUD_CaravanTheyWinPair", "They win this pair"), Fade(ink, 0.8F), Align::Center, false);
    }
    const auto opponent = Str(s, "opponent");
    const int opponentHand = Int(s, "opponentHand"), opponentDeck = s.value("decks", Json::array({0, 0}))[1].get<int>(), myDeck = s.value("decks", Json::array({0, 0}))[0].get<int>();
    Text(40, 50, 17, std::vformat(fusionhud::i18n::Text("$FusionHUD_CaravanOpponentCards", "{}: {} in hand, {} in deck"), std::make_format_args(opponent, opponentHand, opponentDeck)), ink, Align::Left, false);
    if (opponentHand > 0) table::Card(40, 76, 50, {0, 0, {}, Str(s, "opponentBack")}, table::CardLook::Back);
    Text(40, 300, 17, std::vformat(fusionhud::i18n::Text("$FusionHUD_CaravanYourDeck", "Your deck: {}"), std::make_format_args(myDeck)), ink, Align::Left, false);
    const bool opening = s.value("opening", Json::array({false, false}))[0].get<bool>();
    Text(40, 380, 18,
         myTurn ? (opening ? fusionhud::i18n::Text("$FusionHUD_CaravanYourTurnStart", "Your turn: start a caravan") : fusionhud::i18n::Text("$FusionHUD_CaravanYourTurn", "Your turn"))
                : (Int(s, "winner") < 0 ? std::vformat(fusionhud::i18n::Text("$FusionHUD_CaravanThinking", "{} is thinking..."), std::make_format_args(opponent)) : std::string{}),
         ink, Align::Left, true);
    Wrapped(40, 406, 15, 230, Str(s, "lastMove"), Fade(ink, 0.8F), false, Align::Left);

    const float handW = 76, handStep = 84, handTop = 540;
    float hx = cx - (static_cast<float>(handCount) * handStep - (handStep - handW)) / 2;
    int clickedHand = -1;
    for (int i = 0; i < handCount; ++i, hx += handStep) {
        const bool selected = i == state.hand;
        const float y = handTop - (selected ? 16 : 0);
        table::Card(hx, y, handW, Face(hand[static_cast<std::size_t>(i)]), table::CardLook::Face, selected && state.pick == State::Pick::Hand);
        const Rect box{hx, y, handW, table::CardHeight(handW)};
        if (Hover(box) && Click(box)) clickedHand = i;
    }

    if (Str(s, "phase") == "over") {
        const float w = 420, x = cx - w / 2;
        frames::Panel(x, 240, w, 100, ink, true);
        Text(cx, 270, 26, Str(s, "message"), ink, Align::Center, true);
        const auto leave = fusionhud::i18n::Text("$FusionHUD_Leave", "Leave");
        const std::array<Hint, 1> hints{{{FUSIONUI_PAD_A, "Enter", leave.c_str()}}};
        const int hint = Frame(s, hints, {});
        const auto nav = kit::ReadNav();
        if (armed && (hint == 0 || nav.accept || nav.cancel)) return {.leave = true};
        return {};
    }
    const auto nav = kit::ReadNav();
    const bool picking = state.pick != State::Pick::Hand;
    const auto play = picking ? fusionhud::i18n::Text("$Place", "Place") : fusionhud::i18n::Text("$FusionHUD_Play", "Play");
    const auto discard = fusionhud::i18n::Text("$FusionHUD_CaravanDiscard", "Discard"), disband = fusionhud::i18n::Text("$FusionHUD_CaravanDisband", "Disband");
    const auto back = picking ? fusionhud::i18n::Text("$FusionHUD_Back", "Back") : fusionhud::i18n::Text("$FusionHUD_CaravanForfeit", "Forfeit");
    const auto discardKey = keybinds::KeyName("tableDiscardKey"), disbandKey = keybinds::KeyName("tableDisbandKey");
    const std::array<Hint, 4> hints{{{FUSIONUI_PAD_A, "Enter", play.c_str(), myTurn},
                                     Bound("tableDiscardKey", discardKey, discard.c_str(), myTurn && !picking && !opening),
                                     Bound("tableDisbandKey", disbandKey, disband.c_str(), myTurn && !picking && !opening),
                                     {FUSIONUI_PAD_B, "Tab", back.c_str()}}};
    const int hint = Frame(s, hints, {{fusionhud::i18n::Text("$FusionHUD_Wager", "Wager"), std::to_string(Int(s, "bet"))}, {fusionhud::i18n::Text("$FusionHUD_Caps", "Caps"), std::to_string(s.value("bankroll", 0LL))}});
    if (!armed) return {};
    if (hint == 3 || nav.cancel) {
        if (!picking) return {.leave = true};
        state.pick = State::Pick::Hand;
        return {};
    }
    if (!myTurn) return {};
    if (!picking) {
        state.hand += nav.dx;
        if (clickedHand >= 0) state.hand = clickedHand;
        if ((clickedHand >= 0 || hint == 0 || nav.accept) && handCount > 0) {
            state.pick = State::Pick::Play;
            state.target = 0;
        } else if ((hint == 1 || keybinds::ImPressed("tableDiscardKey")) && handCount > 0) {
            return Act(B21LOTW_MG_ACT_MOVE, 1, state.hand);
        } else if (hint == 2 || keybinds::ImPressed("tableDisbandKey")) {
            state.pick = State::Pick::Disband;
            state.target = 0;
        }
        return {};
    }
    state.target += nav.dx + nav.dy;
    if (clickedTarget >= 0) state.target = clickedTarget;
    if ((clickedTarget >= 0 || hint == 0 || nav.accept) && !targets.empty()) {
        const auto& target = targets[static_cast<std::size_t>(std::clamp(state.target, 0, static_cast<int>(targets.size()) - 1))];
        const bool disband = state.pick == State::Pick::Disband;
        state.pick = State::Pick::Hand;
        return disband ? Act(B21LOTW_MG_ACT_MOVE, 2, -1, target.caravan) : Act(B21LOTW_MG_ACT_MOVE, 0, state.hand, target.caravan, target.card);
    }
    return {};
}
}

Intent Draw(const Json& s, State& state, float deltaSeconds, bool armed, bool refused)
{
    if (refused && state.lastAction != 0) {
        state.notice = state.lastAction == B21LOTW_MG_ACT_MOVE ? fusionhud::i18n::Text("$FusionHUD_CaravanCannotGoThere", "That card cannot go there.") : fusionhud::i18n::Text("$FusionHUD_NotNow", "Not now.");
        state.noticeAge = 0;
    }
    Intent intent;
    const auto phase = Str(s, "phase");
    switch (Int(s, "game")) {
    case B21LOTW_MG_CARAVAN:
        intent = phase == "message" ? Message(s, armed) : phase == "wager" ? CaravanWager(s, state, armed) : CaravanGame(s, state, armed);
        break;
    case B21LOTW_MG_BLACKJACK: intent = phase == "message" ? Message(s, armed) : Blackjack(s, armed); break;
    case B21LOTW_MG_ROULETTE: intent = phase == "message" ? Message(s, armed) : Roulette(s, state, armed); break;
    case B21LOTW_MG_SLOTS: intent = phase == "message" ? Message(s, armed) : Slots(s, state, deltaSeconds, armed); break;
    default: intent.leave = armed; break;
    }
    Notice(state, deltaSeconds);
    if (intent.action != 0) state.lastAction = intent.action;
    return intent;
}
}
