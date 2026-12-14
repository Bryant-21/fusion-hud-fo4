#include "styles/RightCondition.h"
#include "legends/ChoiceView.h"
#include "fusionui/FusionUI.h"
#include "hud/UiText.h"
#include "messagebox/core/MessageBox.h"
#include "styles/common/MenuParts.h"
#include "styles/HudWidgets.h"

#include <algorithm>
#include <cmath>

namespace fusionhud::legends::view {
using namespace menuparts;
using fusionui::fo4::Hint;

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
    input.next = ImGui::IsKeyPressed(ImGuiKey_R, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceLeft, false);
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
    input.next = ImGui::IsKeyPressed(ImGuiKey_R, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceLeft, false);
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
    const std::array<Hint, 3> hints{{
        {FUSIONUI_PAD_Y, "T", reset.c_str(), screen.canReset},
        {FUSIONUI_PAD_X, "R", screen.continueLabel.c_str(), screen.canContinue},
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
    input.next = screen.canContinue && (hint == 1 || nav.accept || ImGui::IsKeyPressed(ImGuiKey_R, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceLeft, false));
    input.cancel = hint == 2 || nav.cancel;
    input.reset = screen.canReset && (hint == 0 || ImGui::IsKeyPressed(ImGuiKey_T, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceUp, false));
    return input;
}
}
