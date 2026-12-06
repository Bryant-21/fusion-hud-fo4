// perkslibrary_small.swf (PerkClipCard over the <S..L>Static and <S..L>DescriptionBG backgrounds). FO4's stat row is
// the first card of each tab: spending a point on it raises the SPECIAL.
#include "styles/common/PerkParts.h"
#include "hud/UiText.h"

namespace fusionhud::perks::parts {
    namespace {
        constexpr ImU32 kLine = IM_COL32(44, 38, 26, 255);  // a mod's white line-art Vault Boy, inked dark
        constexpr float kCardW = 170, kPitch = 190, kCardsY = 172, kK = kCardW / card::kWidth;

        constexpr ImU32 Rgb(std::uint32_t rgb, int alpha = 255) {
            return IM_COL32(rgb >> 16 & 0xFF, rgb >> 8 & 0xFF, rgb & 0xFF, alpha);
        }
        // Measured from the <S..L>Static band and box rim and the <S..L>DescriptionBG gradient (top, middle, bottom).
        struct Look {
            ImU32 base, band, rim, descTop, descMid, descBottom;
        };
        constexpr std::array<Look, kSpecials> kLooks{{
            {Rgb(0x8bd1b2), Rgb(0x84a882), Rgb(0x7f9e70), Rgb(0xccd6bc), Rgb(0xede8d4), Rgb(0xb5c5aa)},
            {Rgb(0xcab983), Rgb(0x997147), Rgb(0x836c43), Rgb(0xd1c2aa), Rgb(0xede6d3), Rgb(0xc4b798)},
            {Rgb(0xf6e8be), Rgb(0x539aa7), Rgb(0x65908e), Rgb(0xc2dacd), Rgb(0xe9e7d4), Rgb(0xa5cfd0)},
            {Rgb(0xf4eacf), Rgb(0xdd9b46), Rgb(0xdb913d), Rgb(0xe0cfa6), Rgb(0xede6d1), Rgb(0xddbc8e)},
            {Rgb(0xf0e6d2), Rgb(0xc7be9c), Rgb(0xb8a97f), Rgb(0xc3bda2), Rgb(0xe6e0cc), Rgb(0xc6c3a8)},
            {Rgb(0xf7ebdb), Rgb(0xd4876e), Rgb(0xd7976f), Rgb(0xdfc4ac), Rgb(0xeee7d4), Rgb(0xe4d0af)},
            {Rgb(0xf0e6d2), Rgb(0xa89ba5), Rgb(0xb0a2a9), Rgb(0xcdc7c2), Rgb(0xede7d4), Rgb(0xcdc7c2)},
        }};
        constexpr ImU32 kFaceRim = Rgb(0xf4eddd), kBoxFill = Rgb(0xf2e1c1), kTitle = Rgb(0xf6f4de), kInk = Rgb(0x111111),
                        kPointsInk = Rgb(0x323232), kOutline = Rgb(0x181c1d), kStarDark = Rgb(0x303431), kStarLight = Rgb(0xf1ebe3),
                        kSelector = Rgb(0xf5cb5b), kGold = Rgb(0xf1cf56), kGoldSide = Rgb(0xecae34), kKeyhole = Rgb(0x51340f);

        constexpr float kWinX = 3.5F, kWinY = 36, kWinW = 221.5F, kWinH = 174.5F;
        struct Patch {
            ImU32 color;
            std::vector<card::Point> points;
        };
        const std::vector<Patch>& Pattern(int special) {
            static const auto patterns = [] {
                std::array<std::vector<Patch>, kSpecials> out;
                const auto add = [](std::vector<Patch>& to, std::uint32_t rgb, std::vector<card::Point> points) {
                    if (auto clipped = card::ClipToRect(std::move(points), 0, 0, 1, 1); clipped.size() >= 3) to.push_back({Rgb(rgb), std::move(clipped)});
                };
                const auto circle = [](float cx, float cy, float radius) {
                    std::vector<card::Point> points;
                    for (int i = 0; i < 40; ++i) {
                        const float a = static_cast<float>(i) * 6.28318F / 40;
                        points.push_back({cx + std::cos(a) * radius / kWinW, cy + std::sin(a) * radius / kWinH});
                    }
                    return points;
                };
                for (const bool right : {false, true}) {
                    const auto x = [right](float v) { return right ? 1 - v : v; };
                    add(out[0], 0xf5e8cf, {{x(0), 0}, {x(0.34F), 0}, {x(0), 0.52F}});
                    add(out[0], 0xafdbbf, {{x(0.13F), 0}, {x(0.24F), 0}, {x(0), 0.37F}, {x(0), 0.2F}});
                    add(out[0], 0xb2efcd, {{x(0), 0}, {x(0.07F), 0}, {x(0), 0.11F}});
                }
                add(out[1], 0xcaa275, circle(0.5F, 0.5F, 108));
                add(out[1], 0xd0ac7f, circle(0.53F, 0.47F, 68));
                constexpr std::array<float, 8> top{-0.2F, -0.1F, 0.2F, 0.3F, 0.7F, 0.8F, 1.1F, 1.2F}, low{0.06F, 0.14F, 0.35F, 0.42F, 0.58F, 0.65F, 0.86F, 0.94F};
                constexpr std::array<std::uint32_t, 7> stripes{0x99d6d1, 0xacb7b1, 0xe3cdcf, 0x99d6d1, 0xe3cdcf, 0xacb7b1, 0x99d6d1};
                for (std::size_t i = 0; i < stripes.size(); ++i)
                    add(out[2], stripes[i], {{top[i], 0}, {top[i + 1], 0}, {low[i + 1], 0.3F}, {low[i + 1], 1}, {low[i], 1}, {low[i], 0.3F}});
                for (int i = 0; i < 24; ++i) {
                    const float a = static_cast<float>(i) * 6.28318F / 24, half = 3.14159F / 24 / 2;
                    add(out[3], 0xe9c37c, {{0.5F, 0.62F}, {0.5F + std::cos(a - half) * 2, 0.62F + std::sin(a - half) * 2.5F},
                                           {0.5F + std::cos(a + half) * 2, 0.62F + std::sin(a + half) * 2.5F}});
                }
                add(out[3], 0xebdca1, circle(0.5F, 0.62F, 73));
                add(out[3], 0xf4eacf, circle(0.5F, 0.62F, 62));
                add(out[4], 0xf5ecb5, {{0, 0}, {0.72F, 0}, {0, 0.5F}});
                add(out[4], 0xcde8d5, {{0, 0.8F}, {0.75F, 0.36F}, {0.75F, 0.6F}, {0.3F, 1}, {0, 1}});
                add(out[4], 0xe2c49d, {{0.4F, 1}, {1, 0.5F}, {1, 0.57F}, {0.48F, 1}});
                add(out[4], 0xf5ecb5, {{0.66F, 1}, {1, 0.68F}, {1, 1}});
                add(out[5], 0xccac9d, {{0, 0.04F}, {0.7F, 1}, {0.27F, 1}, {0, 0.6F}});
                add(out[5], 0xd25867, {{0, 0.6F}, {0.27F, 1}, {0, 1}});
                add(out[5], 0xe08372, {{0.43F, 0}, {0.55F, 0}, {1, 0.62F}, {1, 0.8F}});
                add(out[5], 0xc29582, {{0.55F, 0}, {1, 0}, {1, 0.62F}});
                add(out[6], 0xaebcc5, {{0, 0}, {1, 0}, {1, 0.5F}, {0.63F, 0.87F}, {1, 1.24F}, {0, 1.24F}, {0.37F, 0.87F}, {0, 0.5F}});
                add(out[6], 0xa3a8bc, {{0.09F, 0}, {0.94F, 0}, {0.94F, 0.32F}, {0.6F, 0.76F}, {0.52F, 0.8F}, {0.44F, 0.76F}, {0.09F, 0.32F}});
                add(out[6], 0x9397b0, {{0.52F, 0.84F}, {0.62F, 0.88F}, {0.85F, 1.1F}, {0.2F, 1.1F}, {0.42F, 0.88F}});
                return out;
            }();
            return patterns[static_cast<std::size_t>(std::clamp(special, 0, kSpecials - 1))];
        }

        ImU32 Mix(ImU32 color, ImU32 toward, float amount) {
            const auto channel = [&](int shift) {
                const float a = static_cast<float>(color >> shift & 0xFF), b = static_cast<float>(toward >> shift & 0xFF);
                return static_cast<ImU32>(a + (b - a) * amount) << shift;
            };
            return channel(IM_COL32_R_SHIFT) | channel(IM_COL32_G_SHIFT) | channel(IM_COL32_B_SHIFT) | (color & IM_COL32_A_MASK);
        }

        std::vector<ImVec2> RoundRect(float x, float y, float w, float h, float r) {
            std::vector<ImVec2> points;
            const std::array<ImVec2, 4> corners{{{x + w - r, y + r}, {x + w - r, y + h - r}, {x + r, y + h - r}, {x + r, y + r}}};
            for (std::size_t c = 0; c < corners.size(); ++c)
                for (int i = 0; i <= 4; ++i) {
                    const float a = -1.5708F + (static_cast<float>(c) + static_cast<float>(i) / 4) * 1.5708F;
                    points.push_back({corners[c].x + std::cos(a) * r, corners[c].y + std::sin(a) * r});
                }
            return points;
        }

        // The fo76 style's card font.
        ImFont* CardFont() {
            auto* font = fusionui::modern::theme::CurrentFonts().card;
            return font ? font : Font(false);
        }
        float CardWidth(float size, std::string_view text) { return CardFont()->CalcTextSizeA(Px(size), FLT_MAX, 0, text.data(), text.data() + text.size()).x / Px(1); }
        void CardText(float x, float y, float size, std::string_view text, ImU32 color, Align align) {
            if (align != Align::Left) x -= CardWidth(size, text) / (align == Align::Center ? 2 : 1);
            kit::Canvas()->AddText(CardFont(), Px(size), At(x, y), color, text.data(), text.data() + text.size());
        }
        void CardParagraph(Rect box, float size, std::string_view text, ImU32 color) {
            constexpr float kLeading = 1.12F;
            auto* font = CardFont();
            const auto lines = [&](float at) {
                std::vector<std::string_view> out;
                const char *begin = text.data(), *end = begin + text.size();
                while (begin < end) {
                    const char* newline = std::find(begin, end, '\n');
                    const char* next = font->CalcWordWrapPosition(Px(at), begin, newline, Px(box.width));
                    if (next == begin && next != newline) ++next;
                    out.emplace_back(begin, static_cast<std::size_t>(next - begin));
                    begin = next;
                    while (begin < end && (*begin == ' ' || *begin == '\r')) ++begin;
                    if (begin == newline && begin < end) ++begin;
                }
                return out;
            };
            const float fitted = card::ShrinkToFit(size, size * 0.55F, box.height,
                                                   [&](float at) { return static_cast<float>(lines(at).size()) * at * kLeading; });
            const auto shown = lines(fitted);
            float y = box.y + (box.height - static_cast<float>(shown.size()) * fitted * kLeading) / 2;
            for (const auto line : shown) {
                CardText(box.x + box.width / 2, y, fitted, line, color, Align::Center);
                y += fitted * kLeading;
            }
        }

        void Padlock(float x, float y, float k) {
            auto* canvas = kit::Canvas();
            const auto p = [&](float u, float v) { return At(x + u * k, y + v * k); };
            for (const auto& [color, width] : {std::pair{kOutline, 5.0F}, {kGold, 2.5F}}) {
                canvas->PathLineTo(p(4, 15));
                canvas->PathArcTo(p(11.5F, 11), Px(7.5F * k), 3.14159F, 6.28318F, 16);
                canvas->PathLineTo(p(19, 15));
                canvas->PathStroke(color, 0, Px(width * k));
            }
            canvas->AddRectFilled(p(0, 14), p(23, 32), kOutline, Px(2 * k));
            canvas->AddRectFilled(p(1.5F, 15.5F), p(21.5F, 30.5F), kGold, Px(1.5F * k));
            canvas->AddRectFilled(p(1.5F, 15.5F), p(5, 30.5F), kGoldSide, Px(1.5F * k));
            canvas->AddCircleFilled(p(11.5F, 21), Px(3.2F * k), kOutline);
            canvas->AddTriangleFilled(p(9.5F, 22), p(13.5F, 22), p(14.5F, 28), kOutline);
            canvas->AddTriangleFilled(p(9.5F, 22), p(14.5F, 28), p(8.5F, 28), kOutline);
            canvas->AddCircleFilled(p(11.5F, 21), Px(2 * k), kKeyhole);
        }

        void Card(Frame& f, Cell cell, const Entry& entry, float x, float y, bool selected) {
            const auto& view = f.view;
            const auto look = kLooks[static_cast<std::size_t>(cell.col)];
            const bool restricted = card::LevelRestricted(entry, view.level);
            const bool dim = !entry.owned && !entry.available;
            const auto c = [&](ImU32 color) { return dim ? Mix(color, kOutline, 0.45F) : color; };
            const auto s = [&](float u, float v) { return ImVec2{x + u * kK, y + v * kK}; };
            const auto at = [&](float u, float v) { return At(x + u * kK, y + v * kK); };
            const float k = kK;
            auto* canvas = kit::Canvas();

            const auto shadow = RoundRect(x + 1.5F * k, y + 3 * k, card::kWidth * k, card::kHeight * k, 8 * k);
            f.Shape(shadow, IM_COL32(0, 0, 0, 102));
            const auto face = RoundRect(x, y, card::kWidth * k, card::kHeight * k, 8 * k);
            f.Shape(face, c(kFaceRim));
            const Rect window{x + kWinX * k, y + kWinY * k, kWinW * k, kWinH * k};
            f.Plate(window, c(look.base));
            for (const auto& patch : Pattern(cell.col)) {
                std::vector<ImVec2> points;
                for (const auto& [u, v] : patch.points) points.push_back(s(kWinX + u * kWinW, kWinY + v * kWinH));
                f.Shape(points, c(patch.color));
            }
            f.Art(entry, {x + 10 * k, y + 40 * k, 209 * k, 168 * k}, kLine);

            const ShadowScope bare(TextShadow::None);
            canvas->AddRectFilled(at(3.5F, 3.5F), at(225, 36), c(look.band), Px(5 * k), ImDrawFlags_RoundCornersTopRight);
            const auto name = cell.row == 0 ? Caption("+1 " + entry.name) : Caption(entry.name);
            const auto [titleX, titleY] = s(131, 6.5F);
            Text(titleX, titleY, 24 * k, name, c(kTitle), Align::Center, true, 176 * k);

            canvas->AddRectFilled(at(-11.5F, -7.5F), at(38.5F, 42.5F), c(kFaceRim), Px(10 * k));
            canvas->AddRectFilled(at(-9, -5), at(36, 40), c(look.rim), Px(8 * k));
            canvas->AddRectFilled(at(-5.5F, -1.5F), at(32.5F, 36.5F), c(kBoxFill), Px(5 * k));
            const auto value = std::to_string(cell.row == 0 ? entry.displayRank : cell.row);
            const auto [valueX, valueY] = s(13.5F, -4.5F);
            CardText(valueX, valueY, 40 * k, value, c(kPointsInk), Align::Center);

            canvas->AddRectFilledMultiColor(at(4.4F, 212.5F), at(224.8F, 249), c(look.descTop), c(look.descTop), c(look.descMid), c(look.descMid));
            canvas->AddRectFilledMultiColor(at(4.4F, 249), at(224.8F, 313.1F), c(look.descMid), c(look.descMid), c(look.descBottom), c(look.descBottom));
            canvas->AddRect(at(3.4F, 211.5F), at(225.8F, 314.1F), c(kPointsInk), Px(4 * k), 0, Px(2 * k));
            const auto info = selected ? InfoOf(f) : Info{};
            const auto text = selected ? info.text : Split(entry.description).text;
            const auto [descX, descY] = s(9, 218.4F);
            CardParagraph({descX, descY, 209 * k, 46 * k}, 14 * k, text, c(kInk));

            std::array<ImVec2, 4> tile;
            for (std::size_t i = 0; i < tile.size(); ++i) {
                const float a = -0.14F + static_cast<float>(i) * 1.5708F + 0.7854F;
                tile[i] = at(19.4F + std::cos(a) * 18.4F, 290.2F + std::sin(a) * 18.4F);
            }
            canvas->AddConvexPolyFilled(tile.data(), 4, c(look.rim));
            canvas->AddPolyline(tile.data(), 4, c(kOutline), ImDrawFlags_Closed, Px(1.2F * k));
            const auto special = Caption(std::string{view.chart.Special(cell.col).substr(0, 1)});
            const auto [letterX, letterY] = s(19.4F, 276);
            CardText(letterX + 1.2F * k, letterY + 0.8F * k, 26 * k, special, c(kFaceRim), Align::Center);
            CardText(letterX, letterY, 26 * k, special, c(kOutline), Align::Center);

            const int stars = std::max(1, entry.displayMaxRank);
            const float right = card::kRibbonRight, left = right - card::RibbonWidth(stars), top = 264.8F;
            const std::array ribbon{at(left, top + 5.5F), at(right - 6.5F, top + 5.5F), at(right - 5.5F, top + 1.5F), at(right - 2.5F, top),
                                    at(right, top + 1.5F), at(right, top + 26.4F), at(left, top + 26.4F), at(left + 7, top + 16)};
            canvas->AddConcavePolyFilled(ribbon.data(), static_cast<int>(ribbon.size()), c(look.band));
            canvas->AddPolyline(ribbon.data(), static_cast<int>(ribbon.size()), c(kOutline), ImDrawFlags_Closed, Px(1.2F * k));
            for (int i = 0; i < stars; ++i) {
                const auto [starX, starY] = s(card::StarX(i, stars), 281);
                const auto star = GridStarAt(entry, i, view.points);
                if (star == Star::Empty) {
                    StarGlyph(starX, starY, 8.5F * k, Star::Full, c(kStarDark));
                    continue;
                }
                StarGlyph(starX + 1.3F * k, starY + 0.9F * k, 8.5F * k, Star::Full, c(kStarDark));
                StarGlyph(starX, starY, 8.5F * k, star, c(kStarLight));
            }

            if (restricted) {
                const auto number = std::to_string(entry.level);
                const auto [numberX, numberY] = s(218, 290);
                CardText(numberX, numberY, 20 * k, number, kInk, Align::Right);
                CardText(numberX - CardWidth(20 * k, number) - 3 * k, numberY + 6 * k, 12 * k, view.texts.requiresLevel, kInk, Align::Right);
                const auto [lockX, lockY] = s(103.5F, 309);
                Padlock(lockX, lockY, k);
            }
            if (selected) canvas->AddRect(at(-1.7F, -1.7F), at(card::kWidth + 1.7F, card::kHeight + 1.7F), kSelector, Px(10 * k), 0, Px(6 * k));
        }
    }

    void Fo76Cards(Frame& f) {
        const auto ink = f.ink;
        const auto& view = f.view;
        const auto& chart = view.chart;
        const int tab = f.state.cursor.col;
        f.Backdrop(IM_COL32(0, 0, 0, 215));

        const auto name = fusionhud::i18n::Text("$FusionHUD_PerkCards", "Perk Cards");
        ScreenTitle(40, 20, 40, name, ink);
        Text(1240, 24, 18, Caption(std::vformat(fusionhud::i18n::Text("$FusionHUD_PerkPointsN", "Perk Points {}"), std::make_format_args(view.points))), ink, Align::Right, true);
        Text(1240, 48, 15, Caption(std::format("{} {}", view.texts.level, view.level)), Fade(ink, 0.8F), Align::Right, false);
        frames::Bar(1080, 72, 160, 5, view.xp, ink);

        constexpr float kTabW = 110, kTabsX = 640 - kTabW * kSpecials / 2;
        for (int col = 0; col < kSpecials; ++col) {
            const auto* stat = chart.At({0, col});
            if (!stat) continue;
            const Rect box{kTabsX + kTabW * col, 84, kTabW - 8, 62};
            f.Tab(col, box);
            const bool on = col == tab;
            if (on) Highlight(box, ink);
            else if (Hover(box)) Highlight(box, Fade(ink, 0.3F));
            const auto color = on ? OnHighlight(ink) : Fade(ink, 0.6F);
            const auto letter = Caption(stat->name);
            Text(box.x + box.width / 2, TextTop(box.y + 2, 38, 30), 30, letter.substr(0, 1), color, Align::Center, true);
            Text(box.x + box.width / 2, TextTop(box.y + 40, 18, 14, false), 14, std::to_string(stat->displayRank), color, Align::Center, false);
        }

        std::vector<int> cards;
        for (int row = 0; row < static_cast<int>(chart.rows.size()); ++row)
            if (chart.At({row, tab})) cards.push_back(row);
        const auto at = std::ranges::find(cards, f.state.cursor.row);
        const float index = at == cards.end() ? 0 : static_cast<float>(at - cards.begin());
        const float span = static_cast<float>(cards.size()) * kPitch - (kPitch - kCardW) + 80;
        const float maxScroll = std::max(0.0F, span - 1280);
        const float target = std::clamp(index * kPitch - (640 - kCardW / 2 - 40), 0.0F, maxScroll);
        f.state.scroll += (target - f.state.scroll) * std::min(1.0F, ImGui::GetIO().DeltaTime * 12);

        for (std::size_t i = 0; i < cards.size(); ++i) {
            const Cell cell{cards[i], tab};
            const bool selected = cell == f.state.cursor;
            const Rect box{40 + static_cast<float>(i) * kPitch - f.state.scroll, kCardsY - (selected ? 12.0F : 0.0F), kCardW, card::kHeight * kK};
            f.Place(cell, box);
            if (box.x + box.width < 0 || box.x > 1280) continue;
            Card(f, cell, *chart.At(cell), box.x, box.y, selected);
        }

        if (f.selected) {
            const auto info = InfoOf(f);
            constexpr float x = 190, width = 900, y = 452;
            if (!info.requirements.empty() || info.stars > 0 || !info.notice.empty()) {
                frames::Panel(x, y, width, 96, ink);
                for (int s = 0; s < info.stars; ++s)
                    StarGlyph(x + width - 24 - (info.stars - 1 - s) * 22.0F, y + 22, 8, StarAt(s, info.filled, info.starOnOffer, 1), ink);
                if (!info.requirements.empty()) Wrapped(x + 24, y + 12, 16, width - 60 - info.stars * 22.0F, info.requirements, ink, false, Align::Left);
                if (!info.notice.empty()) Text(640, y + 62, 18, Caption(info.notice), ink, Align::Center, true, width - 40);
            }
        }
        f.hint = HintBar(f, ink);
        frames::MenuPlate(Caption(name));
    }
}
