#include "styles/common/SendSettler.h"
#include "styles/common/MenuParts.h"
#include "styles/common/MessageBox.h"
#include "hud/UiText.h"
#include "lockterm/core/LockTerm.h"

#include <algorithm>
#include <array>

namespace fusionhud::sendsettler {
    using namespace menuparts;

    std::optional<int> Draw(const View& view, int& selected, bool armed) {
        const auto confirm = fusionhud::i18n::Text("$CONFIRM", "CONFIRM"), cancel = fusionhud::i18n::Text("$CANCEL", "CANCEL");
        if (!view.question.empty()) {
            const int pressed = messagebox::Draw({view.question, {confirm, cancel}}, selected, armed, 1);
            if (pressed < 0) return std::nullopt;
            return pressed == 0 ? kConfirm : kCancel;
        }

        static int first{};  // render thread
        constexpr int kRows = 12;
        constexpr float kPitch = 32;
        const auto ink = fusionui::fo76::theme::MenuInk();
        const int count = static_cast<int>(view.rows.size()), rows = std::min(count, kRows);
        const float width = FamilyNow() == Family::Skyrim ? 560.0F : 520.0F, x = (Width() - width) / 2;
        const float head = view.title.empty() ? 18.0F : Classic() ? 30.0F : 56.0F, list = rows * kPitch;
        const float height = head + list + 16, top = std::max(40.0F, (720 - height) / 2);
        if (view.title.empty()) frames::Panel(x, top, width, height, ink, true);
        else frames::TitledPanel(x, top, width, height, view.title, ink, true);

        const auto nav = kit::ReadNav();
        int step = nav.dy;
        if (ImGui::IsKeyPressed(ImGuiKey_PageDown) || ImGui::IsKeyPressed(ImGuiKey_GamepadR2)) step += kRows;
        if (ImGui::IsKeyPressed(ImGuiKey_PageUp) || ImGui::IsKeyPressed(ImGuiKey_GamepadL2)) step -= kRows;
        const Rect area{x + 20, top + head, width - 40, list};
        if (const float wheel = ImGui::GetIO().MouseWheel; wheel != 0 && Hover(area)) step += wheel > 0 ? -1 : 1;
        selected = messagebox::Move(selected, step, count);
        first = lockterm::ListFirst(first, selected, count, rows);

        const bool mouseMoved = ImGui::GetIO().MouseDelta.x != 0 || ImGui::GetIO().MouseDelta.y != 0;
        std::optional<int> picked;
        for (int i = first; i < first + rows; ++i) {
            const auto& entry = view.rows[static_cast<std::size_t>(i)];
            const Rect row{area.x, area.y + static_cast<float>(i - first) * kPitch, area.width - (count > rows ? 12.0F : 0.0F), kPitch - 4};
            if (Hover(row)) {
                if (mouseMoved) selected = i;
                if (Click(row)) picked = i;
            }
            const bool lit = i == selected;
            if (lit) Highlight(row, Fade(ink, entry.enabled ? 1.0F : 0.25F));
            Text(row.x + 14, TextTop(row.y, row.height, 18, false), 18, Caption(entry.name), lit && entry.enabled ? OnHighlight(ink) : Fade(ink, entry.enabled ? 1.0F : 0.4F),
                 Align::Left, false, row.width - 28);
        }
        if (count > rows) {
            const auto thumb = messagebox::ScrollThumb(list, static_cast<float>(count) * kPitch, static_cast<float>(first) * kPitch);
            Box(area.x + area.width - 3, area.y, 3, list, Fade(ink, 0.18F));
            Box(area.x + area.width - 3, area.y + thumb.top, 3, thumb.height, ink);
        }

        const bool enabled = count > 0 && view.rows[static_cast<std::size_t>(selected)].enabled;
        const std::array<fusionui::fo4::Hint, 2> hints{{{FUSIONUI_PAD_A, "Enter", confirm.c_str(), enabled}, {FUSIONUI_PAD_B, "Tab", cancel.c_str()}}};
        const int clicked = ScreenHints(hints, ink, armed);
        if (!armed) return std::nullopt;
        if (nav.cancel || clicked == 1) return kCancel;
        if (nav.accept || clicked == 0) picked = selected;
        return picked && *picked < count && view.rows[static_cast<std::size_t>(*picked)].enabled ? picked : std::nullopt;
    }
}
