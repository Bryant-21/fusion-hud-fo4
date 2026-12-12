#include "styles/common/Special.h"
#include "styles/common/MenuParts.h"
#include "hud/UiText.h"

#include <cmath>

namespace fusionhud::special {
    using namespace menuparts;

    namespace {
        // specialmenu.swf, on its 1280 x 720 stage: Background_mc spans x 267 - 1022, y 90 - 643; the list's rows start at
        // y 133.5 (List_mc at 299, 75 x 1.219, its border 48 down); PointCounter_tf (331, 496) and its "POINTS AVAILABLE"
        // under the list; the Vault Boy (VBHolder_mc 539, 121 plus the clips' own 182 - 375 x 70 - 325) at x 721 - 914,
        // y 191 - 446; Description_tf (659, 509) 335 wide below it.
        constexpr float kPanelX = 265, kPanelTop = 81, kPanelWidth = 760, kPanelHeight = 565;
        constexpr float kColumnX = 659, kColumnWidth = 335, kDivider = 648;

        struct Stage {
            Placement at;
            float X(float x) const { return at.x + x * at.scale; }
            float Y(float y) const { return at.y + y * at.scale; }
            float S(float size) const { return size * at.scale; }
            Rect R(const Row& row) const { return {X(row.x), Y(row.y), S(row.width), S(row.height)}; }
        };

        void Arrow(float cx, float cy, float size, bool right, ImU32 color) {
            const float d = right ? size : -size;
            kit::Canvas()->AddTriangleFilled(At(cx + d * 0.5F, cy), At(cx - d * 0.5F, cy - size), At(cx - d * 0.5F, cy + size), color);
        }

        void Pips(float x, float cy, float width, float height, int value, ImU32 color) {
            const float pitch = width / kMaxValue;
            for (int i = 0; i < kMaxValue; ++i)
                Box(x + pitch * static_cast<float>(i), cy - height / 2, pitch - std::max(1.0F, pitch * 0.2F), height,
                    Fade(color, i < value ? 1.0F : 0.2F));
        }

        // SPECIAL_ListEntry: the label from 24 of its 275, Value_tf centred on 234.5 between DecrementArrow (207) and
        // IncrementArrow (261), which take clicks on every row; drawn here on the lit one.
        void StatRow(const Stage& stage, const Row& row, bool lit, int points, ImU32 ink) {
            const auto box = stage.R(row);
            if (lit) Highlight(box, ink);
            const auto color = lit ? OnHighlight(ink) : ink;
            const float w = box.width, cy = box.y + box.height / 2, size = stage.S(16);
            Text(box.x + w * 0.03F, TextTop(box.y, box.height, stage.S(22), true), stage.S(22), Caption(Initial(row.label)), color, Align::Left, true);
            Text(box.x + w * 0.1F, TextTop(box.y, box.height, size, false), size, Caption(row.label), color, Align::Left, false, w * 0.33F);
            Pips(box.x + w * 0.45F, cy, w * 0.265F, stage.S(9), row.value, color);
            Text(box.x + w * 0.853F, TextTop(box.y, box.height, stage.S(20), true), stage.S(20), std::to_string(row.value), color, Align::Center, true);
            if (!lit) return;
            const float arrow = stage.S(6);
            Arrow(box.x + w * 0.753F, cy, arrow, false, Fade(color, CanLower(row.value) ? 1.0F : 0.3F));
            Arrow(box.x + w * 0.949F, cy, arrow, true, Fade(color, CanRaise(row.value, points) ? 1.0F : 0.3F));
        }

        // Name_ListEntry: "Name:" from 24, the name right-aligned to 272; while it is typed, a caret after it.
        void NameRow(const Stage& stage, const View& view, ImU32 ink) {
            const auto& row = view.rows[0];
            const auto box = stage.R(row);
            const bool lit = view.selected == 0;
            if (lit) Highlight(box, ink);
            const auto color = lit ? OnHighlight(ink) : ink;
            const float size = stage.S(18), top = TextTop(box.y, box.height, size, false), right = box.x + box.width * 0.97F;
            Text(box.x + box.width * 0.03F, top, size, Caption(view.nameLabel), color, Align::Left, false, box.width * 0.3F);
            Text(right, top, size, row.label, color, Align::Right, false, box.width * 0.62F);
            if (view.editing && std::fmod(view.time, 1.0F) < 0.6F)
                Line(right + stage.S(3), box.y + box.height * 0.2F, right + stage.S(3), box.y + box.height * 0.8F, color, 2);
        }
    }

    std::optional<int> PressOffName(const View& view) {
        const Stage stage{NoBorder(Width())};
        if (!view.editing || Hover(stage.R(view.rows[0])) || !HoverHint({stage.X(kPanelX), stage.Y(kPanelTop), stage.S(kPanelWidth), stage.S(kPanelHeight)}) ||
            !ImGui::IsMouseClicked(ImGuiMouseButton_Left))
            return std::nullopt;
        for (int i = 1; i < kRows; ++i)
            if (Hover(stage.R(view.rows[static_cast<std::size_t>(i)]))) return i;
        return 0;
    }

    void Draw(const View& view) {
        const auto ink = fusionui::fo76::theme::MenuInk();
        const Stage stage{NoBorder(Width())};
        frames::TitledPanel(stage.X(kPanelX), stage.Y(kPanelTop), stage.S(kPanelWidth), stage.S(kPanelHeight), view.caption, ink, true);
        if (!frames::ClassicFrame())
            Line(stage.X(kDivider), stage.Y(kPanelTop + 60), stage.X(kDivider), stage.Y(kPanelTop + kPanelHeight - 14), Fade(ink, 0.3F));

        NameRow(stage, view, ink);
        for (int i = 1; i < kRows; ++i) StatRow(stage, view.rows[static_cast<std::size_t>(i)], view.selected == i, view.points, ink);

        const auto& last = view.rows.back();
        const float cx = stage.X(last.x + last.width / 2), below = last.y + last.height;
        Text(cx, stage.Y(below + 30), stage.S(15), Caption(fusionhud::i18n::Text("$POINTS AVAILABLE", "Points Available")), Fade(ink, 0.8F), Align::Center);
        Text(cx, stage.Y(below + 52), stage.S(52), std::to_string(view.points), ink, Align::Center, true);

        if (view.selected < 1 || view.selected >= kRows) return;
        const auto& stat = view.rows[static_cast<std::size_t>(view.selected)];
        Text(stage.X(kColumnX), stage.Y(466), stage.S(24), Caption(stat.label), ink, Align::Left, true, stage.S(kColumnWidth));
        Wrapped(stage.X(kColumnX), stage.Y(502), stage.S(17), stage.S(kColumnWidth), view.description, ink, false, Align::Left);
    }
}
