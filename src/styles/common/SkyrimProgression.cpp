#include "styles/common/SkyrimProgression.h"
#include "skyrim/ConstellationRules.h"
#include "styles/common/PerkParts.h"
#include "hud/Keybinds.h"
#include "hud/UiText.h"
#include "fusionui/fo76/Theme.h"

#include <array>
#include <format>

namespace fusionhud::skyrim {
namespace {
using namespace menuparts;
using fusionui::fo4::Hint;
using perks::Star;
using perks::parts::StarGlyph;

constexpr ImU32 kStarLight = IM_COL32(214, 228, 255, 255);

bool MouseMoved() { return ImGui::GetIO().MouseDelta.x != 0 || ImGui::GetIO().MouseDelta.y != 0; }
float Progress(float experience, float threshold) { return threshold > 0 ? std::clamp(experience / threshold, 0.0F, 1.0F) : 1.0F; }

Intent LevelUp(const Data& data, State& state, bool armed, bool busy)
{
    const auto& character = data.character;
    if (character.pendingLevelUps <= 0) {
        if (busy) return {};
        if (character.perkPoints <= 0) return {.close = true};
        state.screen = Screen::Skills;
        return {};
    }
    const auto ink = fusionui::fo76::theme::MenuInk();
    const float cx = Width() / 2;
    const int nextLevel = character.level - character.pendingLevelUps + 1;
    const float inner = frames::TitledPanel(cx - 330, frames::kScreenBoxTop, 660, (Classic() ? 26.0F : 52.0F) + 202, std::vformat(fusionhud::i18n::Text("$FusionHUD_LevelNumber", "Level {}"), std::make_format_args(nextLevel)), ink);
    Text(cx, TextTop(inner + 4, 24, 16, false), 16, fusionhud::i18n::Text("$FusionHUD_ChooseAttribute", "Choose an attribute to increase"), Fade(ink, 0.85F), Align::Center, false);

    struct Choice {
        int attribute;
        std::string name;
        std::string extra;
    };
    const std::array<Choice, 3> choices{{{kMagicka, fusionhud::i18n::Text("$FusionHUD_Magicka", "Magicka"), ""},
                                         {kHealth, fusionhud::i18n::Text("$health", "Health"), ""},
                                         {kStamina, fusionhud::i18n::Text("$FusionHUD_Stamina", "Stamina"), fusionhud::i18n::Text("$FusionHUD_CarryWeightBonus", "+5 Carry Weight")}}};
    const auto nav = kit::ReadNav();
    int at = 0;
    for (int i = 0; i < 3; ++i)
        if (choices[static_cast<std::size_t>(i)].attribute == state.attribute) at = i;
    if (armed) at = std::clamp(at + nav.dx, 0, 2);
    bool accept = armed && nav.accept;
    for (int i = 0; i < 3; ++i) {
        const auto& choice = choices[static_cast<std::size_t>(i)];
        const Rect box{cx - 300 + static_cast<float>(i) * 205, inner + 44, 190, 120};
        if (armed && Hover(box)) {
            if (MouseMoved()) at = i;
            if (Click(box)) at = i, accept = true;
        }
        if (i == at) Highlight(box, ink);
        const auto color = i == at ? OnHighlight(ink) : ink;
        Text(box.x + box.width / 2, box.y + 16, 22, Caption(choice.name), color, Align::Center, true);
        Text(box.x + box.width / 2, box.y + 50, 26, "+10", color, Align::Center, false);
        Text(box.x + box.width / 2, box.y + 88, 14, choice.extra, Fade(color, 0.85F), Align::Center, false);
    }
    state.attribute = choices[static_cast<std::size_t>(at)].attribute;
    const auto choose = fusionhud::i18n::Text("$FusionHUD_Choose", "Choose"), later = fusionhud::i18n::Text("$FusionHUD_Later", "Later");
    const std::array<Hint, 2> hints{{{FUSIONUI_PAD_A, "Enter", choose.c_str(), !busy}, {FUSIONUI_PAD_B, "Tab", later.c_str()}}};
    const int hint = ScreenHints(hints, ink);
    frames::MenuPlate(Caption(fusionhud::i18n::Text("$FusionHUD_LevelUp", "Level Up")));
    if (!armed) return {};
    if (nav.cancel || hint == 1) return {.close = true};
    if ((accept || hint == 0) && !busy) return {.attribute = state.attribute};
    return {};
}

Intent Skills(const Data& data, State& state, bool armed)
{
    const auto ink = fusionui::fo76::theme::MenuInk();
    const float cx = Width() / 2, width = 640, x = cx - width / 2, pitch = 26;
    const auto name = fusionhud::i18n::Text("$FusionHUD_Skills", "Skills");
    const float inner = frames::TitledPanel(x, frames::kScreenBoxTop, width, 600, name, ink);
    Text(cx, TextTop(inner, 24, 16, false), 16, std::vformat(fusionhud::i18n::Text("$FusionHUD_PerksToIncrease", "Perks to increase: {}"), std::make_format_args(data.character.perkPoints)), Fade(ink, 0.85F), Align::Center, false);
    const int count = static_cast<int>(data.skills.size());
    const auto nav = kit::ReadNav();
    if (armed) state.skill = std::clamp(state.skill + nav.dy, 0, std::max(count - 1, 0));
    bool accept = armed && nav.accept;
    for (int i = 0; i < count; ++i) {
        const auto& skill = data.skills[static_cast<std::size_t>(i)];
        const Rect box{x + 24, inner + 32 + static_cast<float>(i) * pitch, width - 48, pitch - 3};
        if (armed && Hover(box)) {
            if (MouseMoved()) state.skill = i;
            if (Click(box)) state.skill = i, accept = true;
        }
        if (i == state.skill) Highlight(box, ink);
        const auto color = i == state.skill ? OnHighlight(ink) : ink;
        Text(box.x + 12, TextTop(box.y, box.height, 17, false), 17, skill.name, color, Align::Left, false, 230);
        frames::Bar(box.x + 280, box.y + box.height / 2 - 2, 190, 4, Progress(skill.experience, skill.threshold), color);
        const float right = box.x + box.width - 12;
        Text(right, TextTop(box.y, box.height, 17, false), 17, std::format("{:.0f}", skill.base), color, Align::Right, false);
        if (skill.legendary > 0) StarGlyph(right - 44, box.y + box.height / 2, 7, Star::Full, color);
    }
    const auto perkTree = fusionhud::i18n::Text("$FusionHUD_PerkTree", "Perk Tree"), close = fusionhud::i18n::Text("$FusionHUD_Close", "Close");
    const std::array<Hint, 2> hints{{{FUSIONUI_PAD_A, "Enter", perkTree.c_str(), count > 0}, {FUSIONUI_PAD_B, "Tab", close.c_str()}}};
    const int hint = ScreenHints(hints, ink);
    frames::MenuPlate(Caption(name));
    if (!armed) return {};
    if (nav.cancel || hint == 1) return {.close = true};
    if ((accept || hint == 0) && count > 0) {
        state.screen = Screen::Tree;
        state.fromList = true;
        state.node = -1;
        state.confirmLegendary = false;
    }
    return {};
}

void Sky()
{
    kit::Canvas()->AddRectFilled({0, 0}, ImGui::GetIO().DisplaySize, IM_COL32(5, 8, 20, 240));
    const auto width = static_cast<std::uint32_t>(std::max(Width(), 1.0F));
    for (std::uint32_t i = 0; i < 160; ++i) {
        const std::uint32_t h = (i + 1) * 2654435761U;
        Box(static_cast<float>(h % width), static_cast<float>((h >> 11) % 720), 1.5F, 1.5F,
            Fade(kStarLight, 0.12F + static_cast<float>((h >> 23) % 45) / 100));
    }
}

Intent Tree(const Data& data, State& state, bool armed, bool busy)
{
    if (data.skills.empty()) return {.close = true};
    state.skill = std::clamp(state.skill, 0, static_cast<int>(data.skills.size()) - 1);
    const auto& skill = data.skills[static_cast<std::size_t>(state.skill)];
    const auto& nodes = skill.nodes;
    const int count = static_cast<int>(nodes.size());
    const auto ink = fusionui::fo76::theme::MenuInk();
    const float cx = Width() / 2;
    Sky();

    Text(40, 28, 17, std::vformat(fusionhud::i18n::Text("$FusionHUD_PerksToIncrease", "Perks to increase: {}"), std::make_format_args(data.character.perkPoints)), ink,
         Align::Left, false);
    Text(Width() - 40, 28, 17, std::vformat(fusionhud::i18n::Text("$FusionHUD_LevelNumber", "Level {}"), std::make_format_args(data.character.level)), ink, Align::Right,
         false);
    frames::Bar(Width() - 190, 54, 150, 5, Progress(data.character.experience, data.character.threshold), ink);
    Text(cx, 22, 34, Caption(skill.name), ink, Align::Center, true);
    Text(cx, 66, 20, std::format("{:.0f}", skill.base), ink, Align::Center, false);
    frames::Bar(cx - 100, 96, 200, 5, Progress(skill.experience, skill.threshold), ink);
    if (skill.legendary > 0) {
        StarGlyph(cx - 46, 120, 7, Star::Full, ink);
        Text(cx - 34, 111, 15, std::vformat(fusionhud::i18n::Text("$FusionHUD_LegendaryN", "Legendary {}"), std::make_format_args(skill.legendary)), ink, Align::Left, false);
    }

    // The root (node 0) has no perk and is not drawn; the rest fill the sky between the header and the card.
    std::vector<Point> source;
    for (int i = 1; i < count; ++i) source.push_back({nodes[static_cast<std::size_t>(i)].x, nodes[static_cast<std::size_t>(i)].y});
    auto placed = Fit(source, 180, 160, Width() - 360, 370);
    placed.insert(placed.begin(), Point{});
    if (state.node < 1 || state.node >= count) {
        state.node = count > 1 ? 1 : -1;
        for (int i = count - 1; i > 0; --i)
            if (nodes[static_cast<std::size_t>(i)].eligible) state.node = i;
    }

    const auto nav = kit::ReadNav();
    if (armed && !state.confirmLegendary && state.node > 0 && (nav.dx != 0 || nav.dy != 0))
        state.node = Step(placed, state.node, static_cast<float>(nav.dx), static_cast<float>(nav.dy), 0);

    for (int i = 1; i < count; ++i)
        for (const auto child : nodes[static_cast<std::size_t>(i)].children) {
            if (child < 1 || child >= static_cast<std::uint32_t>(count)) continue;
            const bool lit = nodes[static_cast<std::size_t>(i)].rank > 0 && nodes[child].rank > 0;
            const auto a = placed[static_cast<std::size_t>(i)], b = placed[child];
            Line(a.x, a.y, b.x, b.y, Fade(kStarLight, lit ? 0.75F : 0.25F), 1.5F);
        }
    for (int i = 1; i < count; ++i) {
        const auto& node = nodes[static_cast<std::size_t>(i)];
        const auto at = placed[static_cast<std::size_t>(i)];
        const bool taken = node.rank > 0;
        const float glow = taken ? 1.0F : node.eligible ? 0.7F : 0.3F, radius = 9;
        if (taken) kit::Canvas()->AddCircleFilled(At(at.x, at.y), Px(radius * 1.9F), Fade(kStarLight, 0.2F), 20);
        StarGlyph(at.x, at.y, radius, taken ? Star::Full : node.eligible ? Star::Available : Star::Empty, Fade(kStarLight, glow));
        if (node.maxRank > 1) Text(at.x, at.y + 12, 12, std::format("{}/{}", node.rank, node.maxRank), Fade(kStarLight, glow * 0.8F), Align::Center, false);
        const Rect hit{at.x - 18, at.y - 18, 36, 36};
        if (armed && !state.confirmLegendary && Click(hit)) state.node = i;
        if (i == state.node) {
            kit::Canvas()->AddCircle(At(at.x, at.y), Px(radius + 9), Fade(kStarLight, 0.9F), 24, Px(1.5F));
            Text(at.x + radius + 16, at.y - 10, 16, node.name, Fade(kStarLight, 0.95F), Align::Left, false);
        }
    }

    const Node* selected = state.node > 0 ? &nodes[static_cast<std::size_t>(state.node)] : nullptr;
    const bool canTake = selected && selected->eligible && selected->rank < selected->maxRank && data.character.perkPoints > 0 && !busy;
    const bool canLegendary = skill.canMakeLegendary && !busy;
    if (!skill.canMakeLegendary) state.confirmLegendary = false;

    const Rect card{cx - 400, 560, 800, 104};
    frames::Panel(card.x, card.y, card.width, card.height, ink);
    const float textX = card.x + 24, textWidth = card.width - 48;
    if (state.confirmLegendary) {
        Text(textX, card.y + 10, 20, std::vformat(fusionhud::i18n::Text("$FusionHUD_MakeSkillLegendary", "Make {} legendary?"), std::make_format_args(skill.name)), ink, Align::Left, true, textWidth);
        Wrapped(textX, card.y + 40, 15, textWidth, fusionhud::i18n::Text("$FusionHUD_MakeLegendaryEffect", "Its level returns to 15 and the perks of its tree return as perk points."), ink, false, Align::Left);
    } else if (selected) {
        Text(textX, card.y + 10, 20, Caption(selected->name), ink, Align::Left, true, textWidth - 120);
        Text(card.x + card.width - 24, card.y + 12, 16, std::vformat(fusionhud::i18n::Text("$FusionHUD_RankOfMax", "Rank {}/{}"), std::make_format_args(selected->rank, selected->maxRank)), ink, Align::Right, false);
        const float y = Wrapped(textX, card.y + 38, 15, textWidth, selected->description, ink, false, Align::Left);
        if (selected->requiredSkill > 0 && selected->rank < selected->maxRank && y < card.y + card.height - 14)
            Text(textX, y, 14, std::vformat(fusionhud::i18n::Text("$FusionHUD_RequiresSkill", "Requires {} {:.0f}"), std::make_format_args(skill.name, selected->requiredSkill)), Fade(ink, 0.65F), Align::Left, false, textWidth);
    } else {
        Text(textX, card.y + 10, 18, fusionhud::i18n::Text("$FusionHUD_SkillHasNoPerks", "This skill has no perks."), ink, Align::Left, false, textWidth);
    }

    const auto yes = fusionhud::i18n::Text("$FusionHUD_Yes", "Yes"), no = fusionhud::i18n::Text("$FusionHUD_No", "No"), takePerk = fusionhud::i18n::Text("$FusionHUD_TakePerk", "Take Perk"),
               makeLegendary = fusionhud::i18n::Text("$FusionHUD_MakeLegendary", "Make Legendary"), back = fusionhud::i18n::Text("$FusionHUD_Back", "Back");
    const auto legendaryKey = fusionhud::keybinds::KeyName("makeLegendaryKey");
    std::vector<Hint> hints;
    enum Action { Take, Legendary, Back, Yes, No };
    std::vector<Action> actions;
    const auto add = [&](Hint hint, Action action) { hints.push_back(hint), actions.push_back(action); };
    if (state.confirmLegendary) {
        add({FUSIONUI_PAD_A, "Enter", yes.c_str(), canLegendary}, Yes);
        add({FUSIONUI_PAD_B, "Tab", no.c_str()}, No);
    } else {
        add({FUSIONUI_PAD_A, "Enter", takePerk.c_str(), canTake}, Take);
        if (skill.canMakeLegendary) add({fusionhud::keybinds::Pad("makeLegendaryKey"), legendaryKey.c_str(), makeLegendary.c_str(), canLegendary}, Legendary);
        add({FUSIONUI_PAD_B, "Tab", back.c_str()}, Back);
    }
    const int clicked = ScreenHints(hints, ink);
    frames::MenuPlate(Caption(fusionhud::i18n::Text("$FusionHUD_PerkTree", "Perk Tree")));
    if (!armed) return {};
    const auto pressed = [&](Action action) {
        if (clicked >= 0 && actions[static_cast<std::size_t>(clicked)] == action) return true;
        switch (action) {
        case Take:
        case Yes: return nav.accept;
        case Legendary: return fusionhud::keybinds::ImPressed("makeLegendaryKey");
        default: return nav.cancel;
        }
    };
    if (state.confirmLegendary) {
        if (pressed(No)) state.confirmLegendary = false;
        else if (pressed(Yes) && canLegendary) {
            state.confirmLegendary = false;
            return {.legendary = true};
        }
        return {};
    }
    if (pressed(Back)) {
        if (!state.fromList) return {.close = true};
        state.screen = Screen::Skills;
        return {};
    }
    if (skill.canMakeLegendary && pressed(Legendary) && canLegendary) state.confirmLegendary = true;
    else if (pressed(Take) && canTake) return {.perk = state.node};
    return {};
}
}

Intent Draw(const Data& data, State& state, bool armed, bool busy)
{
    switch (state.screen) {
    case Screen::LevelUp: return LevelUp(data, state, armed, busy);
    case Screen::Skills: return Skills(data, state, armed);
    default: return Tree(data, state, armed, busy);
    }
}
}
