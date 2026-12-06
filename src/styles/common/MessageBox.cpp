#include "styles/common/MessageBox.h"
#include "styles/common/MenuParts.h"
#include "styles/starfield/Palette.h"
#include "hud/UiText.h"

#include <array>
#include <atomic>
#include <functional>

namespace fusionhud::messagebox {
    using namespace menuparts;

    namespace {
        std::atomic_bool g_scrollBody{true};
        BodyScroll g_scroll;  // render thread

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
            constexpr float kSize = 26 / 1.5F, kBodyCap = 330;
            const float cx = Width() / 2, x = cx - kWidth / 2;
            const float full = PadWrappedHeight(kSize, kWidth - 44 / 1.5F, view.body), text = std::min(full, kBodyCap);
            const int rows = listed ? std::min(count, kVisibleButtons) : 0;
            const float height = std::max(73 / 1.5F, 16 + text + (text > 0 ? 14.0F : 0.0F) + (rows > 0 ? rows * kPitch + 4 : 0.0F) + 12);
            const float top = std::max(40.0F, (720 - height) / 2);
            frames::Panel(x, top, kWidth, height, ink);

            float y = top + 16;
            if (text > 0) {
                const bool scroll = g_scrollBody && full > text;
                const float offset = scroll ? BodyOffset(view.body, full, text, kSize + 5, {x, top, kWidth, height}) : 0.0F;
                kit::Canvas()->PushClipRect(At(x, y - 4), At(x + kWidth, y + text + 2), true);
                PadWrapped(x + 22 / 1.5F, y - offset, kSize, kWidth - 44 / 1.5F, view.body, ink, false, Align::Left);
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
                const int first = FirstVisible(selected, count);
                for (int i = first; i < count && i < first + rows; ++i) {
                    const Rect row{x + 20 / 1.5F, y, kWidth - 40 / 1.5F, kRow};
                    if (Hover(row)) {
                        if (hovered) *hovered = i;
                        if (mouseMoved) selected = i;
                        if (armed && Click(row)) chosen = i;
                    }
                    const bool lit = i == selected;
                    if (lit) Highlight(row, ink);
                    else Fill(row.x, row.y, row.width, row.height, sf::kGlassRow);
                    Text(row.x + 27 / 1.5F, TextTop(row.y, row.height, 12, false), 12, view.buttons[static_cast<std::size_t>(i)], lit ? OnHighlight(ink) : ink,
                         Align::Left, false, row.width - 30);
                    y += kPitch;
                }
            }
            const std::string label = listed ? fusionhud::i18n::Text("$ACCEPT", "ACCEPT") : count == 1 ? view.buttons.front() : fusionhud::i18n::Text("$OK", "OK");
            const fusionui::fo4::Hint hint{FUSIONUI_PAD_A, "E", label.c_str()};
            if (ScreenHints({&hint, 1}, ink, armed) == 0)
                chosen = listed ? selected : 0;
            if (armed && nav.accept && count > 0) chosen = selected;
            if (armed && nav.cancel && cancel >= 0 && cancel < count) chosen = cancel;
            return count > 0 ? chosen : -1;
        }
    }

    void SetBodyScroll(bool on) { g_scrollBody = on; }

    int Draw(const View& view, int& selected, bool armed, int cancel, int* hovered) {
        if (FamilyNow() == Family::Starfield) return StarfieldDraw(view, selected, armed, cancel, hovered);
        const auto ink = fusionui::fo76::theme::MenuInk();
        const int count = static_cast<int>(view.buttons.size());
        const float width = FamilyNow() == Family::Skyrim ? 560.0F : Classic() ? 520.0F : 500.0F, cx = Width() / 2, x = cx - width / 2;
        constexpr float kPitch = 34, kBodyCap = 330, kSize = 18;
        const float full = PadWrappedHeight(kSize, width - 50, view.body), body = std::min(full, kBodyCap);
        const int rows = std::min(count, kVisibleButtons);
        const float height = 24 + body + (body > 0 ? 22.0F : 0.0F) + rows * kPitch + 14;
        const float top = std::max(40.0F, (720 - height) / 2);
        frames::Panel(x, top, width, height, ink, true);  // MessageBoxMenu BGRect_mc

        float y = top + 22;
        if (body > 0) {
            const bool scroll = g_scrollBody && full > body;
            const float offset = scroll ? BodyOffset(view.body, full, body, kSize + 5, {x, top, width, height}) : 0.0F;
            kit::Canvas()->PushClipRect(At(x, y - 4), At(x + width, y + body + 2), true);
            PadWrapped(cx, y - offset, kSize, width - 50, view.body, ink, false, Align::Center);
            kit::Canvas()->PopClipRect();
            if (scroll) ScrollBar(x + width - 14, y, body, full, offset, ink);
            y += body + 22;
        }

        const auto nav = kit::ReadNav();
        selected = Move(selected, nav.dy, count);
        const int first = FirstVisible(selected, count);
        const bool mouseMoved = ImGui::GetIO().MouseDelta.x != 0 || ImGui::GetIO().MouseDelta.y != 0;
        int chosen = -1;
        if (hovered) *hovered = -1;
        for (int i = first; i < count && i < first + rows; ++i) {
            const Rect row{x + 24, y, width - 48, kPitch - 4};
            if (Hover(row)) {
                if (hovered) *hovered = i;
                if (mouseMoved) selected = i;
                if (armed && Click(row)) chosen = i;
            }
            if (i == selected) Highlight(row, ink);
            Text(cx, TextTop(row.y, row.height, 18, false), 18, Caption(view.buttons[static_cast<std::size_t>(i)]), i == selected ? OnHighlight(ink) : ink, Align::Center, false,
                 row.width - 16);
            y += kPitch;
        }
        const float listTop = y - rows * kPitch;
        if (first > 0) kit::Canvas()->AddTriangleFilled(At(cx - 7, listTop - 3), At(cx + 7, listTop - 3), At(cx, listTop - 10), ink);
        if (first + rows < count) kit::Canvas()->AddTriangleFilled(At(cx - 7, y), At(cx + 7, y), At(cx, y + 7), ink);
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

    void DrawChoices(std::span<const Choice> choices, bool gamepad) {
        const auto ink = fusionui::fo76::theme::MenuInk();
        // shortcut: the stock movie is placed as on a 16:9 screen, centred; read its viewport if a narrower one misplaces it.
        const float dx = (Width() - 1280) / 2;
        const auto box = ChoicesBox(choices, 10);
        if (box.width <= 0) return;
        frames::Panel(box.x + dx, box.y, box.width, box.height, ink);
        for (const auto& choice : choices) {
            const Rect row{choice.x + dx, choice.y, choice.width, choice.height};
            const bool lit = choice.pressed && choice.enabled;
            if (lit) Highlight(row, ink);
            const auto color = lit ? OnHighlight(ink) : Fade(ink, choice.enabled ? 1.0F : 0.35F);
            const float key = row.height, size = std::clamp(row.height * 0.7F, 12.0F, 20.0F);
            const bool first = KeyFirst(choice.button);
            ChoiceKey(first ? row.x : row.x + row.width - key, row.y, key, choice.button, gamepad, color);
            Text(first ? row.x + key + 4 : row.x + row.width - key - 4, TextTop(row.y, row.height, size, false), size, Caption(choice.label), color,
                 first ? Align::Left : Align::Right, false, row.width - key - 8);
        }
    }
}
