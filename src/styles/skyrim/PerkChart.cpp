#include "styles/common/PerkParts.h"
#include "hud/UiText.h"

namespace fusionhud::perks::parts {
    namespace {
        constexpr std::array<float, 11> kSway{0, -70, 40, -40, 75, -55, 25, 85, -75, 15, -25};
        constexpr ImU32 kStarLight = IM_COL32(214, 228, 255, 255);

        ImVec2 NodeAt(int row, float cx, float scale) { return {cx + kSway[static_cast<std::size_t>(row % 11)] * scale, 550 - row * 39.0F * scale}; }

        void Constellation(Frame& f, int col, float cx, float scale, float alpha, bool live) {
            const auto& chart = f.view.chart;
            std::optional<ImVec2> previous;
            for (int row = 0; row < static_cast<int>(chart.rows.size()); ++row) {
                const auto* entry = chart.At({row, col});
                if (!entry) continue;
                const auto at = NodeAt(row, cx, scale);
                if (previous) Line(previous->x, previous->y, at.x, at.y, Fade(kStarLight, alpha * (entry->owned ? 0.7F : 0.25F)), 1.5F);
                previous = at;
            }
            for (int row = 0; row < static_cast<int>(chart.rows.size()); ++row) {
                const auto* entry = chart.At({row, col});
                if (!entry) continue;
                const auto at = NodeAt(row, cx, scale);
                const float glow = entry->owned ? 1.0F : entry->available ? 0.6F : 0.25F;
                const float radius = (row == 0 ? 11.0F : 8.0F) * scale;
                kit::Canvas()->AddCircleFilled(At(at.x, at.y), Px(radius * 1.8F), Fade(kStarLight, alpha * glow * 0.18F), 20);
                StarGlyph(at.x, at.y, radius, entry->owned || entry->available ? Star::Full : Star::Empty, Fade(kStarLight, alpha * glow));
                if (!live) continue;
                const Rect hit{at.x - 18, at.y - 18, 36, 36};
                f.Place({row, col}, hit);
                if (f.state.cursor == Cell{row, col}) {
                    kit::Canvas()->AddCircle(At(at.x, at.y), Px(radius + 9), Fade(kStarLight, 0.9F), 24, Px(1.5F));
                    Text(at.x + radius + 16, at.y - 10, 16, entry->name, Fade(kStarLight, 0.95F), Align::Left, false);
                }
            }
        }
    }

    void SkyrimTrees(Frame& f) {
        const auto ink = f.ink;
        const auto& view = f.view;
        const int col = f.state.cursor.col;
        f.Backdrop(IM_COL32(5, 8, 20, 240));
        for (std::uint32_t i = 0; i < 140; ++i) {
            const std::uint32_t h = (i + 1) * 2654435761U;
            const float x = static_cast<float>(h % 1280), y = static_cast<float>((h >> 11) % 600);
            Box(x, y, 1.5F, 1.5F, Fade(kStarLight, 0.15F + static_cast<float>((h >> 23) % 50) / 100));
        }

        Text(40, 28, 17, Caption(std::vformat(fusionhud::i18n::Text("$FusionHUD_PerksToIncrease", "Perks to increase: {}"), std::make_format_args(view.points))), ink, Align::Left, false);
        Text(1240, 28, 17, std::format("{} {}", Caption(view.texts.level), view.level), ink, Align::Right, false);
        frames::Bar(1090, 54, 150, 5, view.xp, ink);

        for (const int side : {-1, 1}) {
            const int other = (col + side + kSpecials) % kSpecials;
            const float cx = 640 + side * 470.0F;
            Constellation(f, other, cx, 0.6F, 0.35F, false);
            const auto name = Caption(std::string{view.chart.Special(other)});
            const Rect tab{cx - 110, 64, 220, 36};
            f.Tab(other, tab);
            Text(cx, 70, 20, (side < 0 ? "\xE2\x97\x80 " : "") + name + (side > 0 ? " \xE2\x96\xB6" : ""), Fade(ink, Hover(tab) ? 0.9F : 0.55F), Align::Center, false);
        }
        f.TabKeys(46, 1234, 81, 16);
        Constellation(f, col, 640, 1.0F, 1.0F, true);
        if (const auto* stat = view.chart.At({0, col})) {
            Text(640, 62, 34, Caption(stat->name), ink, Align::Center, false);
            Text(640, 104, 20, std::to_string(stat->displayRank), ink, Align::Center, false);
        }

        if (f.selected) {
            const auto info = InfoOf(f);
            const Rect panel{240, 574, 800, 92};
            frames::Panel(panel.x, panel.y, panel.width, panel.height, ink);
            f.Art(*f.selected, {panel.x + 14, panel.y + 6, 100, 80}, kStarLight);
            const float x = panel.x + 130, width = panel.width - 150;
            Text(x, panel.y + 8, 20, Caption(info.name), ink, Align::Left, false, width - 120);
            if (info.stars > 0) Text(panel.x + panel.width - 16, panel.y + 10, 16, std::format("{}/{}", info.filled, info.stars), ink, Align::Right, false);
            const auto& line = info.notice.empty() ? info.text : info.notice;
            float y = Wrapped(x, panel.y + 36, 15, width, line, ink, false, Align::Left);
            if (info.notice.empty() && !info.requirements.empty() && y < panel.y + panel.height - 12)
                Text(x, y, 13, info.requirements, Fade(ink, 0.65F), Align::Left, false, width);
        }
        f.hint = HintBar(f, ink);
    }
}
