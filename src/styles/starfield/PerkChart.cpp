#include "styles/common/PerkParts.h"
#include "hud/UiText.h"

namespace fusionhud::perks::parts {
    namespace {
        constexpr ImU32 kPatch = IM_COL32(22, 36, 52, 255), kLineArt = IM_COL32(236, 240, 244, 255);
        std::string TierName(int tier) {
            switch (tier) {
            case 0: return fusionhud::i18n::Text("$FusionHUD_TierNovice", "Novice");
            case 1: return fusionhud::i18n::Text("$FusionHUD_TierAdvanced", "Advanced");
            case 2: return fusionhud::i18n::Text("$FusionHUD_TierExpert", "Expert");
            default: return fusionhud::i18n::Text("$FusionHUD_TierMaster", "Master");
            }
        }

        void Pips(float x, float y, float size, int count, int filled, ImU32 ink) {
            for (int i = 0; i < count; ++i) {
                const float px = x + i * (size + 4);
                if (i < filled) Box(px, y, size, size, ink);
                else kit::Canvas()->AddRect(At(px, y), At(px + size, y + size), Fade(ink, 0.6F), 0, 0, Px(1));
            }
        }

        void Patch(Frame& f, const Entry& entry, Cell cell, Rect box, ImU32 ink) {
            f.Place(cell, box);
            f.Plate(box, kPatch);
            f.Art(entry, {box.x + 6, box.y + 6, box.width - 12, box.height - 12}, kLineArt);
            auto* canvas = kit::Canvas();
            if (!entry.owned && !entry.available) Box(box.x, box.y, box.width, box.height, IM_COL32(0, 0, 0, 130));
            const bool selected = f.state.cursor == cell;
            canvas->AddRect(At(box.x, box.y), At(box.x + box.width, box.y + box.height), selected ? ink : Fade(ink, entry.owned ? 0.6F : 0.25F), 0, 0,
                            Px(selected ? 2.5F : 1.0F));
        }
    }

    void StarfieldSkills(Frame& f) {
        const auto ink = f.ink;
        const auto& view = f.view;
        const auto& chart = view.chart;
        const int tab = f.state.cursor.col;
        f.Backdrop(IM_COL32(10, 17, 27, 235));

        ScreenTitle(40, 18, 40, fusionhud::i18n::Text("$FusionHUD_Skills", "Skills"), ink);
        const auto points = Caption(std::vformat(fusionhud::i18n::Text("$FusionHUD_SkillPointsHeader", "Skill Points  {}"), std::make_format_args(view.points)));
        const float pointsW = TextWidth(16, points) + 28;
        frames::Panel(1240 - pointsW, 22, pointsW, 30, ink);
        Text(1240 - pointsW / 2, TextTop(22, 30, 16), 16, points, ink, Align::Center, true);
        Text(1240 - pointsW - 20, TextTop(22, 30, 15), 15, Caption(std::format("{} {}", view.texts.level, view.level)), Fade(ink, 0.75F), Align::Right, true);

        constexpr float kTabW = 820.0F / kSpecials;
        for (int col = 0; col < kSpecials; ++col) {
            const Rect box{40 + col * kTabW, 74, kTabW - 4, 30};
            f.Tab(col, box);
            const bool on = col == tab;
            frames::Panel(box.x, box.y, box.width, box.height, Fade(ink, on || Hover(box) ? 1.0F : 0.5F));
            if (on) Highlight(box, ink);
            Text(box.x + box.width / 2, TextTop(box.y, box.height, 13), 13, Caption(std::string{chart.Special(col)}), on ? OnHighlight(ink) : ink, Align::Center, true,
                 box.width - 8);
        }
        f.TabKeys(22, 874, 89, 16);

        if (const auto* stat = chart.At({0, tab})) {
            Patch(f, *stat, {0, tab}, {40, 124, 110, 110}, ink);
            Text(170, 132, 26, Caption(stat->name), ink, Align::Left, true);
            Text(170, 168, 14, Caption(std::vformat(fusionhud::i18n::Text("$FusionHUD_RankOfMax", "Rank {}/{}"), std::make_format_args(stat->displayRank, stat->displayMaxRank))), Fade(ink, 0.8F), Align::Left, true);
            Pips(170, 194, 14, stat->displayMaxRank, stat->displayRank, ink);
        }
        std::array<int, 4> placed{};
        for (int row = 1; row < static_cast<int>(chart.rows.size()); ++row) {
            const auto* entry = chart.At({row, tab});
            if (!entry) continue;
            const int tier = Tier(row);
            const float y = 254 + tier * 96.0F;
            if (placed[static_cast<std::size_t>(tier)] == 0) {
                Text(40, y + 26, 13, Caption(TierName(tier)), Fade(ink, 0.7F), Align::Left, true);
                Line(40, y + 46, 128, y + 46, Fade(ink, 0.3F));
            }
            const Rect box{140 + placed[static_cast<std::size_t>(tier)]++ * 112.0F, y, 76, 76};
            Patch(f, *entry, {row, tab}, box, ink);
            Pips(box.x, box.y + 82, 8, std::max(1, entry->displayMaxRank), entry->displayRank, ink);
        }

        if (f.selected) {
            const auto info = InfoOf(f);
            const Rect panel{880, 124, 360, 520};
            frames::Panel(panel.x, panel.y, panel.width, panel.height, ink);
            const float x = panel.x + 22, width = panel.width - 44;
            float y = Wrapped(x, panel.y + 20, 22, width, Caption(info.name), ink, true, Align::Left) + 6;
            if (info.stars > 0) {
                Text(x, y, 13, Caption(std::vformat(fusionhud::i18n::Text("$FusionHUD_RankOfMax", "Rank {}/{}"), std::make_format_args(info.filled, info.stars))), Fade(ink, 0.8F), Align::Left, true);
                Pips(x, y + 22, 12, info.stars, info.filled, ink);
                y += 48;
            }
            Line(x, y, x + width, y, Fade(ink, 0.3F));
            y = Wrapped(x, y + 12, 15, width, info.text, ink, false, Align::Left) + 8;
            if (!info.requirements.empty()) Wrapped(x, y, 13, width, info.requirements, Fade(ink, 0.65F), false, Align::Left);
            if (!info.notice.empty()) Wrapped(x, panel.y + panel.height - 48, 15, width, Caption(info.notice), ink, true, Align::Left);
        }
        f.hint = HintBar(f, ink);
    }
}
