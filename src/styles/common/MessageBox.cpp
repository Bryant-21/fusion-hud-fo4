#include "styles/common/MessageBox.h"
#include "styles/common/Dialogue.h"
#include "styles/common/MenuParts.h"
#include "styles/starfield/Palette.h"
#include "hud/Keybinds.h"
#include "hud/UiText.h"
#include "lockterm/core/LockTerm.h"

#include <array>
#include <atomic>
#include <functional>
#include <vector>

namespace fusionhud::messagebox {
    using namespace menuparts;

    namespace {
        std::atomic_bool g_scrollBody{true};
        BodyScroll g_scroll;  // render thread
        int g_first{};        // render thread

        // A right-stick push moves a line, Page Up / Down a view less a line, the wheel (over the box) three lines.
        float BodyOffset(const std::string& body, float content, float view, float line, Rect box) {
            g_scroll.Show(std::hash<std::string>{}(body));
            if (content <= view) return 0;
            float delta = 0;
            if (ImGui::IsKeyPressed(ImGuiKey_PageDown)) delta += view - line;
            if (ImGui::IsKeyPressed(ImGuiKey_PageUp)) delta -= view - line;
            if (ImGui::IsKeyPressed(ImGuiKey_GamepadRStickDown)) delta += line;
            if (ImGui::IsKeyPressed(ImGuiKey_GamepadRStickUp)) delta -= line;
            if (Hover(box)) delta -= ImGui::GetIO().MouseWheel * line * 3;
            return g_scroll.Step(delta, content, view);
        }

        // Line by line, as PadWrapped draws a whole text in one ink; the lines marked kDimLine are faded.
        void Body(float x, float y, float size, float width, std::string_view body, ImU32 ink, Align align) {
            for (bool more = true; more;) {
                const auto newline = body.find('\n');
                more = newline != std::string_view::npos;
                auto line = body.substr(0, newline);
                body.remove_prefix(more ? newline + 1 : body.size());
                const bool dim = line.starts_with(kDimLine);
                if (dim) line.remove_prefix(1);
                y = line.empty() ? y + size + 5 : PadWrapped(x, y, size, width, line, dim ? Fade(ink, 0.4F) : ink, false, align);
            }
        }

        // The button list scrolls only when the selection leaves it (keys, pad, or the wheel over the list), so the row
        // under the mouse stays the row a click picks.
        int FirstRow(Rect list, int& selected, int count, int rows) {
            if (const float wheel = ImGui::GetIO().MouseWheel; wheel != 0 && count > rows && Hover(list)) selected = Move(selected, wheel > 0 ? -1 : 1, count);
            return g_first = lockterm::ListFirst(g_first, selected, count, rows);
        }

        void ScrollBar(float x, float y, float view, float content, float offset, ImU32 ink) {
            const auto thumb = ScrollThumb(view, content, offset);
            fusionui::styles::hudDraw::Box(x, y, 3, view, Fade(ink, 0.18F));
            fusionui::styles::hudDraw::Box(x, y + thumb.top, 3, thumb.height, ink);
        }

        // messageboxmenu.swf: a 750-wide box. Body_tf is $NB_Grotesk_Semibold 26 from (22, 16); the options are
        // MessageBoxButtonEntry rows (Grotesk 18 at 27 in, 35 tall, 7.5 apart) in List_mc 20 in. One option shows as the
        // bottom hint bar's button, as the game's OK [E].
        int StarfieldDraw(const View& view, int& selected, bool armed, int cancel, int* hovered) {
            namespace sf = fusionui::styles::starfield;
            const auto Fill = fusionui::styles::hudDraw::Box;  // messagebox::Box is the stock menu
            const auto menu = fusionui::fo76::theme::MenuInk();
            const auto ink = sf::Ink(sf::kWhite, menu);
            const int count = static_cast<int>(view.buttons.size());
            const bool listed = count > 1;
            constexpr float kWidth = 750 / 1.5F, kRow = 35 / 1.5F, kPitch = kRow + 7.5F / 1.5F;
            constexpr float kSize = 26 / 1.5F, kBodyCap = 330, kLabel = 12, kLine = kLabel + 5;
            const float cx = Width() / 2, x = cx - kWidth / 2;
            const float full = PadWrappedHeight(kSize, kWidth - 44 / 1.5F, view.body), text = std::min(full, kBodyCap);
            const float labelWidth = kWidth - 40 / 1.5F - 30;
            std::vector<float> pitches;
            for (const auto& button : view.buttons)
                pitches.push_back(ChoiceHeight(static_cast<int>(PadWrappedHeight(kLabel, labelWidth, button) / kLine + 0.5F), kRow, kLine) + kPitch - kRow);
            const float chrome = 16 + text + (text > 0 ? 14.0F : 0.0F) + 4 + 12;
            const auto [rows, list] = FitList(pitches, listed ? kVisibleButtons : 0, 640 - chrome);
            const float height = std::max(73 / 1.5F, rows > 0 ? chrome + list : chrome - 4);
            const float top = std::max(40.0F, (720 - height) / 2);
            frames::Panel(x, top, kWidth, height, ink);

            float y = top + 16;
            if (text > 0) {
                const bool scroll = g_scrollBody && full > text;
                const float box = rows > 0 && count > rows ? 16 + text + 14 : height;  // the wheel over a long list moves the list
                const float offset = scroll ? BodyOffset(view.body, full, text, kSize + 5, {x, top, kWidth, box}) : 0.0F;
                kit::Canvas()->PushClipRect(At(x, y - 4), At(x + kWidth, y + text + 2), true);
                Body(x + 22 / 1.5F, y - offset, kSize, kWidth - 44 / 1.5F, view.body, ink, Align::Left);
                kit::Canvas()->PopClipRect();
                if (scroll) ScrollBar(x + kWidth - 9, y, text, full, offset, ink);
                y += text + 14;
            }
            const auto nav = kit::ReadNav();
            selected = Move(selected, nav.dy, count);
            const bool mouseMoved = ImGui::GetIO().MouseDelta.x != 0 || ImGui::GetIO().MouseDelta.y != 0;
            int chosen = -1;
            if (hovered) *hovered = -1;
            if (listed) {
                const int first = FirstRow({x + 20 / 1.5F, y, kWidth - 40 / 1.5F, list}, selected, count, rows);
                for (int i = first; i < count && i < first + rows; ++i) {
                    const auto at = static_cast<std::size_t>(i);
                    const Rect row{x + 20 / 1.5F, y, kWidth - 40 / 1.5F, pitches[at] - (kPitch - kRow)};
                    if (Hover(row)) {
                        if (hovered) *hovered = i;
                        if (mouseMoved) selected = i;
                        if (armed && Click(row)) chosen = i;
                    }
                    const bool lit = i == selected;
                    if (lit) Highlight(row, ink);
                    else Fill(row.x, row.y, row.width, row.height, fusionui::modern::theme::SchemeFill(sf::kGlassRow));
                    PadWrapped(row.x + 27 / 1.5F, TextTop(row.y, kRow, kLabel, false), kLabel, labelWidth, view.buttons[at], lit ? OnHighlight(ink) : ink, false, Align::Left);
                    y += pitches[at];
                }
            }
            const std::string label = listed ? fusionhud::i18n::Text("$ACCEPT", "ACCEPT") : count == 1 ? view.buttons.front() : fusionhud::i18n::Text("$OK", "OK");
            const fusionui::fo4::Hint hint{FUSIONUI_PAD_A, fusionui::fo4::AcceptKeyName(), label.c_str()};
            if (ScreenHints({&hint, 1}, ink, armed) == 0)
                chosen = listed ? selected : 0;
            if (armed && nav.accept && count > 0) chosen = selected;
            if (armed && nav.cancel && cancel >= 0 && cancel < count) chosen = cancel;
            return count > 0 ? chosen : -1;
        }
    }

    void SetBodyScroll(bool on) { g_scrollBody = on; }

    bool AnswerKeyDown() {
        const ImGuiKey kAnswerKeys[]{ImGuiKey_Enter, ImGuiKey_KeypadEnter, fusionui::fo4::AcceptKey(), ImGuiKey_Space, ImGuiKey_R, ImGuiKey_T,
                                         ImGuiKey_GamepadFaceDown, ImGuiKey_GamepadFaceLeft, ImGuiKey_GamepadFaceUp,
                                         ImGuiKey_Escape, ImGuiKey_Tab, ImGuiKey_GamepadFaceRight, ImGuiKey_MouseLeft};
        // Fusion HUD's own keys raise messages too (Scrap All Junk), wherever the player put them.
        return std::ranges::any_of(kAnswerKeys, [](ImGuiKey key) { return ImGui::IsKeyDown(key); }) || fusionhud::keybinds::AnyHeld();
    }

    int Draw(const View& view, int& selected, bool armed, int cancel, int* hovered) {
        if (FamilyNow() == Family::Starfield) return StarfieldDraw(view, selected, armed, cancel, hovered);
        const auto ink = fusionui::fo76::theme::MenuInk();
        const int count = static_cast<int>(view.buttons.size());
        const float width = FamilyNow() == Family::Skyrim ? 560.0F : Classic() ? 520.0F : 500.0F, cx = Width() / 2, x = cx - width / 2;
        constexpr float kPitch = 34, kBodyCap = 330, kSize = 18, kLine = kSize + 5;
        const float full = PadWrappedHeight(kSize, width - 50, view.body), body = std::min(full, kBodyCap);
        const float labelWidth = width - 64;
        std::vector<std::string> labels;
        std::vector<float> pitches;
        for (const auto& button : view.buttons) {
            labels.push_back(Caption(button));
            pitches.push_back(ChoiceHeight(static_cast<int>(PadWrappedHeight(kSize, labelWidth, labels.back()) / kLine + 0.5F), kPitch - 4, kLine) + 4);
        }
        const float chrome = 24 + body + (body > 0 ? 22.0F : 0.0F) + 14;
        const auto [rows, list] = FitList(pitches, kVisibleButtons, 640 - chrome);
        const float height = chrome + list;
        const float top = std::max(40.0F, (720 - height) / 2);
        frames::Panel(x, top, width, height, ink, true);  // MessageBoxMenu BGRect_mc

        float y = top + 22;
        if (body > 0) {
            const bool scroll = g_scrollBody && full > body;
            const float box = count > rows ? 22 + body + 22 : height;  // the wheel over a long list moves the list
            const float offset = scroll ? BodyOffset(view.body, full, body, kSize + 5, {x, top, width, box}) : 0.0F;
            kit::Canvas()->PushClipRect(At(x, y - 4), At(x + width, y + body + 2), true);
            Body(cx, y - offset, kSize, width - 50, view.body, ink, Align::Center);
            kit::Canvas()->PopClipRect();
            if (scroll) ScrollBar(x + width - 14, y, body, full, offset, ink);
            y += body + 22;
        }

        const auto nav = kit::ReadNav();
        selected = Move(selected, nav.dy, count);
        const int first = FirstRow({x + 24, y, width - 48, list}, selected, count, rows);
        const float listTop = y;
        const bool mouseMoved = ImGui::GetIO().MouseDelta.x != 0 || ImGui::GetIO().MouseDelta.y != 0;
        int chosen = -1;
        if (hovered) *hovered = -1;
        for (int i = first; i < count && i < first + rows; ++i) {
            const auto at = static_cast<std::size_t>(i);
            const Rect row{x + 24, y, width - 48, pitches[at] - 4};
            if (Hover(row)) {
                if (hovered) *hovered = i;
                if (mouseMoved) selected = i;
                if (armed && Click(row)) chosen = i;
            }
            if (i == selected) Highlight(row, ink);
            PadWrapped(cx, TextTop(row.y, kPitch - 4, kSize, false), kSize, labelWidth, labels[at], i == selected ? OnHighlight(ink) : ink, false, Align::Center);
            y += pitches[at];
        }
        if (first > 0) kit::Canvas()->AddTriangleFilled(At(cx - 7, listTop - 3), At(cx + 7, listTop - 3), At(cx, listTop - 10), ink);
        if (const float end = listTop + list; first + rows < count) kit::Canvas()->AddTriangleFilled(At(cx - 7, end), At(cx + 7, end), At(cx, end + 7), ink);
        if (armed && nav.accept && count > 0) chosen = selected;
        if (armed && nav.cancel && cancel >= 0 && cancel < count) chosen = cancel;
        return chosen;
    }

    namespace {
        // The keyboard shows the stock arrow (A Down, B Right, X Left, Y Up).
        void ChoiceKey(float x, float y, float size, int button, bool gamepad, ImU32 ink) {
            const float cx = x + size / 2, cy = y + size / 2;
            if (gamepad) {
                constexpr std::array<std::uint32_t, 4> kPad{FUSIONUI_PAD_A, FUSIONUI_PAD_B, FUSIONUI_PAD_X, FUSIONUI_PAD_Y};
                fusionui::common::PadGlyph(kit::Canvas(), At(cx, cy), Px(size * 0.4F), kPad[static_cast<std::size_t>(button) & 3], ink);
                return;
            }
            kit::Canvas()->AddRect(At(x + 2, y + 2), At(x + size - 2, y + size - 2), ink, 0, 0, Px(1));
            constexpr std::array<ImVec2, 4> kDirection{{{0, 1}, {1, 0}, {-1, 0}, {0, -1}}};
            const auto d = kDirection[static_cast<std::size_t>(button) & 3];
            const float r = size * 0.22F;
            kit::Canvas()->AddTriangleFilled(At(cx + d.x * r, cy + d.y * r), At(cx - d.x * r * 0.6F - d.y * r, cy - d.y * r * 0.6F + d.x * r),
                                             At(cx - d.x * r * 0.6F + d.y * r, cy - d.y * r * 0.6F - d.x * r), ink);
        }
    }

    std::array<Box, 4> DrawChoices(std::span<const Choice> choices, bool gamepad, bool list) {
        std::array<Box, 4> boxes{};
        if (choices.empty()) return boxes;
        if (list) {
            // Ends where the cross does, above the subtitles.
            dialogue::View view{.layout = dialogue::Layout::List, .gamepad = gamepad, .bottom = kCrossY + kCrossPitch + kCrossKey / 2 + kCrossLabel + 10};
            int lit = -1;
            for (const int button : dialogue::kListOrder)
                for (const auto& choice : choices) {
                    if (choice.button != button) continue;
                    if (choice.pressed && choice.enabled) lit = static_cast<int>(view.options.size());
                    view.options.push_back({.id = button, .slot = button, .text = choice.label, .said = !choice.enabled, .icon = dialogue::Icon::Key});
                }
            const auto rows = dialogue::DrawList(view, lit);
            for (std::size_t i = 0; i < rows.size(); ++i)
                boxes[static_cast<std::size_t>(view.options[i].slot)] = {rows[i].x - (Width() - 1280) / 2, rows[i].y, rows[i].z, rows[i].w};
            return boxes;
        }
        constexpr float kSize = 16, kMaxLabel = 260;
        const auto ink = fusionui::fo76::theme::MenuInk();
        const float dx = (Width() - 1280) / 2;
        std::vector<CrossCell> cells;
        for (const auto& choice : choices) cells.push_back(CellOf(choice.button, std::min(TextWidth(kSize, Caption(choice.label), false), kMaxLabel)));
        const auto panel = CrossPanel(cells, 10);
        frames::Panel(panel.x + dx, panel.y, panel.width, panel.height, ink);
        for (std::size_t i = 0; i < choices.size(); ++i) {
            const auto& choice = choices[i];
            const auto& cell = cells[i];
            const bool lit = choice.pressed && choice.enabled;
            if (lit) Highlight({cell.box.x - 4 + dx, cell.box.y, cell.box.width + 8, cell.box.height}, ink);
            const auto color = lit ? OnHighlight(ink) : Fade(ink, choice.enabled ? 1.0F : 0.35F);
            ChoiceKey(cell.keyX + dx, cell.keyY, kCrossKey, choice.button, gamepad, color);
            const auto align = choice.button == 1 ? Align::Left : choice.button == 2 ? Align::Right : Align::Center;
            Text(cell.textX + dx, TextTop(cell.textY, kCrossLabel, kSize, false), kSize, Caption(choice.label), color, align, false, kMaxLabel);
            boxes[static_cast<std::size_t>(choice.button) & 3] = cell.box;
        }
        return boxes;
    }
}
