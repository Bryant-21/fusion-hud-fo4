#include "styles/common/Dialogue.h"
#include "styles/common/MenuParts.h"
#include "styles/starfield/Palette.h"
#include "fusionui/fo4/Hud.h"
#include "fusionui/fo76/Theme.h"
#include "fusionui/Icons.h"
#include "hud/UiText.h"
#include "styles/RecordBox.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <span>

namespace fusionhud::dialogue {
    namespace {
        using namespace menuparts;

        ImU32 Color(Rgb rgb, ImU32 ink) {
            return IM_COL32(rgb.r, rgb.g, rgb.b, static_cast<int>(ink >> IM_COL32_A_SHIFT));
        }

        // The whole option takes the check's tint (FO4 tints the button clip, glyph and text alike); one already said
        // drops to kSaidBrightness in FO4 (the game's own 0.4 is unreadable on the box's shade) and XDI's 0.6 alpha elsewhere.
        ImU32 OptionInk(const Option& option, const View& view, ImU32 ink) {
            auto color = option.textColor ? IM_COL32((*option.textColor >> 16) & 0xFF, (*option.textColor >> 8) & 0xFF, *option.textColor & 0xFF,
                                                     static_cast<int>(ink >> IM_COL32_A_SHIFT))
                                          : ink;
            switch (CheckOf(option.difficulty)) {
            case Check::Easy: color = Color(view.tints.easy, ink); break;
            case Check::Medium: color = Color(view.tints.medium, ink); break;
            case Check::Hard: color = Color(view.tints.hard, ink); break;
            case Check::None: break;
            }
            if (!option.said || !view.dim) return color;
            if (FamilyNow() != Family::Fallout4) return Fade(color, 0.6F);
            const auto channel = [&](int shift) { return static_cast<int>(static_cast<float>((color >> shift) & 0xFF) * kSaidBrightness); };
            return IM_COL32(channel(IM_COL32_R_SHIFT), channel(IM_COL32_G_SHIFT), channel(IM_COL32_B_SHIFT), static_cast<int>(color >> IM_COL32_A_SHIFT));
        }

        std::string CheckTag(const Option& option) {
            if (CheckOf(option.difficulty) == Check::None) return {};
            switch (FamilyNow()) {
            case Family::Fallout76: return fusionhud::i18n::Text("$FusionHUD_CheckCharisma", "[CHARISMA]") + " ";
            case Family::Starfield: return fusionhud::i18n::Text("$FusionHUD_CheckPersuadeCaps", "[PERSUADE]") + " ";
            case Family::Skyrim: return fusionhud::i18n::Text("$FusionHUD_CheckPersuade", "(Persuade)") + " ";
            case Family::Fallout3:
            case Family::NewVegas: return fusionhud::i18n::Text("$FusionHUD_CheckSpeech", "[Speech]") + " ";
            default: return {};
            }
        }

        bool Inside(Rect rect, std::optional<ImVec2> cursor) {
            if (!cursor) return false;
            const auto min = At(rect.x, rect.y), max = At(rect.x + rect.width, rect.y + rect.height);
            return cursor->x >= min.x && cursor->x < max.x && cursor->y >= min.y && cursor->y < max.y;
        }

        void IconGlyph(Icon icon, float cx, float cy, float size, ImU32 ink) {
            auto* canvas = kit::Canvas();
            const float r = size / 2, w = std::max(1.0F, size / 12);
            const auto at = [&](float dx, float dy) { return At(cx + dx * r, cy + dy * r); };
            const auto bubble = [&] {
                canvas->AddRect(at(-0.9F, -0.75F), at(0.9F, 0.45F), ink, Px(r * 0.3F), 0, Px(w));
                canvas->AddTriangleFilled(at(-0.45F, 0.4F), at(-0.05F, 0.4F), at(-0.55F, 0.9F), ink);
            };
            switch (icon) {
            case Icon::None:
            case Icon::Key: return;
            case Icon::Barter:
                fusionui::icons::DrawGame(canvas, "currency.caps", at(0, 0), Px(size), ink, 1.0F, false);
                return;
            case Icon::Exit:
                canvas->AddRect(at(-0.85F, -0.9F), at(0.15F, 0.9F), ink, 0, 0, Px(w));
                canvas->AddLine(at(-0.3F, 0), at(0.75F, 0), ink, Px(w * 1.4F));
                canvas->AddTriangleFilled(at(0.95F, 0), at(0.55F, -0.35F), at(0.55F, 0.35F), ink);
                return;
            case Icon::Quest:
            case Icon::QuestInProgress:
                canvas->AddQuad(at(0, -0.95F), at(0.95F, 0), at(0, 0.95F), at(-0.95F, 0), ink, Px(w));
                if (icon == Icon::QuestInProgress) canvas->AddTriangleFilled(at(0, -0.95F), at(0, 0.95F), at(-0.95F, 0), ink);
                else {
                    canvas->AddLine(at(0, -0.5F), at(0, 0.2F), ink, Px(w * 1.5F));
                    canvas->AddCircleFilled(at(0, 0.45F), Px(w), ink);
                }
                return;
            case Icon::Speech:
                bubble();
                for (const float dx : {-0.45F, 0.0F, 0.45F}) canvas->AddCircleFilled(at(dx, -0.15F), Px(w * 1.1F), ink);
                return;
            case Icon::QuestionBubble:
                bubble();
                Text(cx, cy - r * 0.8F, size * 0.75F, "?", ink, Align::Center, true);
                return;
            case Icon::Loop:
                canvas->PathArcTo(at(0, 0), Px(r * 0.75F), -std::numbers::pi_v<float> * 0.35F, std::numbers::pi_v<float> * 1.4F, 20);
                canvas->PathStroke(ink, 0, Px(w * 1.3F));
                canvas->AddTriangleFilled(at(0.75F, -0.75F), at(0.95F, -0.1F), at(0.3F, -0.25F), ink);
                return;
            case Icon::Back:
                canvas->AddLine(at(-0.6F, 0), at(0.9F, 0), ink, Px(w * 1.4F));
                canvas->AddTriangleFilled(at(-0.95F, 0), at(-0.45F, -0.5F), at(-0.45F, 0.5F), ink);
                return;
            case Icon::Special: {
                bubble();
                std::array<ImVec2, 10> star;
                for (int i = 0; i < 10; ++i) {
                    const float a = -std::numbers::pi_v<float> / 2 + static_cast<float>(i) * std::numbers::pi_v<float> / 5;
                    const float k = i % 2 ? 0.17F : 0.42F;
                    star[static_cast<std::size_t>(i)] = at(std::cos(a) * k, -0.15F + std::sin(a) * k);
                }
                // The inner pentagon, then a point on each side: ImGui fills convex shapes only.
                const std::array inner{star[1], star[3], star[5], star[7], star[9]};
                canvas->AddConvexPolyFilled(inner.data(), static_cast<int>(inner.size()), ink);
                for (std::size_t i = 0; i < star.size(); i += 2) canvas->AddTriangleFilled(star[(i + 9) % 10], star[i], star[i + 1], ink);
                return;
            }
            case Icon::Lie:
                bubble();
                for (int i = 0; i < 6; ++i) {
                    const float x0 = -0.6F + static_cast<float>(i) * 0.2F;
                    canvas->AddLine(at(x0, i % 2 ? -0.05F : -0.25F), at(x0 + 0.2F, i % 2 ? -0.25F : -0.05F), ink, Px(w));
                }
                return;
            case Icon::Inventory:
                canvas->AddRect(at(-0.85F, -0.45F), at(0.85F, 0.9F), ink, 0, 0, Px(w));
                canvas->AddRect(at(-0.35F, -0.9F), at(0.35F, -0.45F), ink, 0, 0, Px(w));
                canvas->AddLine(at(-0.85F, 0.1F), at(0.85F, 0.1F), ink, Px(w));
                return;
            }
        }

        // FO4's glyph is part of the tinted button clip, so it takes the option's colour.
        void ButtonKey(float cx, float cy, float size, int slot, bool gamepad, ImU32 ink) {
            auto* canvas = kit::Canvas();
            if (gamepad) {
                constexpr std::array<std::uint32_t, 4> kPad{FUSIONUI_PAD_A, FUSIONUI_PAD_B, FUSIONUI_PAD_X, FUSIONUI_PAD_Y};
                fusionui::common::PadGlyph(canvas, At(cx, cy), Px(size * 0.45F), kPad[static_cast<std::size_t>(slot) & 3], ink);
                return;
            }
            canvas->AddRect(At(cx - size / 2 + 1, cy - size / 2 + 1), At(cx + size / 2 - 1, cy + size / 2 - 1), ink, 0, 0, Px(1.25F));
            constexpr std::array<ImVec2, 4> kDirection{{{0, 1}, {1, 0}, {-1, 0}, {0, -1}}};
            const auto d = kDirection[static_cast<std::size_t>(slot) & 3];
            const float r = size * 0.24F;
            canvas->AddTriangleFilled(At(cx + d.x * r, cy + d.y * r), At(cx - d.x * r * 0.6F - d.y * r, cy - d.y * r * 0.6F + d.x * r),
                                      At(cx - d.x * r * 0.6F + d.y * r, cy - d.y * r * 0.6F - d.x * r), ink);
        }

        void OptionIcon(const Option& option, const View& view, float cx, float cy, float size, ImU32 ink) {
            if (option.icon == Icon::Key) ButtonKey(cx, cy, size * 1.3F, option.slot, view.gamepad, ink);
            else IconGlyph(option.icon, cx, cy, size, ink);
        }

        int Wheel(const View& view, int highlight, std::optional<ImVec2> cursor, ImU32 ink) {
            const float cx = Width() / 2, size = FamilyNow() == Family::Fallout4 ? 16.0F : 15.0F, key = 20, half = 300;
            // A cross of keys that keep their places whatever the labels, under the subtitles (they end at y 640).
            constexpr float kPitch = 26, kCentreY = 674;
            constexpr std::array<ImVec2, 4> kPlace{{{0, 1}, {1, 0}, {-1, 0}, {0, -1}}};
            int hovered = -1;
            float x0 = cx, y0 = kCentreY, x1 = cx, y1 = kCentreY;
            auto* list = kit::Canvas();
            list->ChannelsSplit(2);
            list->ChannelsSetCurrent(1);
            for (std::size_t i = 0; i < view.options.size(); ++i) {
                const auto& option = view.options[i];
                if (option.slot < 0 || option.slot >= kSlots) continue;
                const auto place = kPlace[static_cast<std::size_t>(option.slot)];
                const float keyX = cx + place.x * kPitch, y = kCentreY + place.y * kPitch;
                // The game's own case: the stock movie's upper-casing (DialogueMenu.SetButtonText) read as shouting.
                const auto& label = option.prompt;
                const float textWidth = std::min(TextWidth(size, label, false), half - key - 24);
                const float iconWidth = option.icon == Icon::None ? 0.0F : size + 6;
                const bool left = option.slot == 2;
                const float span = key + 8 + iconWidth + textWidth;
                const Rect box{left ? keyX + key / 2 - span - 4 : keyX - key / 2 - 4, y - key / 2 - 3, span + 8, key + 6};
                if (Inside(box, cursor)) hovered = static_cast<int>(i);
                x0 = std::min(x0, box.x), y0 = std::min(y0, box.y);
                x1 = std::max(x1, box.x + box.width), y1 = std::max(y1, box.y + box.height);
                const bool lit = static_cast<int>(i) == highlight;
                auto color = OptionInk(option, view, ink);
                if (lit) {
                    Highlight(box, color);
                    color = OnHighlight(color);
                }
                ButtonKey(keyX, y, key, option.slot, view.gamepad, color);
                float x = left ? keyX - key / 2 - 8 : keyX + key / 2 + 8;
                if (option.icon != Icon::None) {
                    IconGlyph(option.icon, left ? x - size / 2 : x + size / 2, y, size, color);
                    x += left ? -iconWidth : iconWidth;
                }
                Text(x, y - size / 2 - 1, size, label, color, left ? Align::Right : Align::Left, false, textWidth);
            }
            list->ChannelsSetCurrent(0);
            if (x1 > x0 && FamilyNow() == Family::Fallout4) frames::PanelBacking(x0 - 6, y0 - 4, x1 - x0 + 12, y1 - y0 + 8, ink, true);
            list->ChannelsMerge();
            return hovered;
        }

        constexpr float kFo4ListShare = 0.56F, kFo76ListShare = 0.425F, kStarfieldListWidth = 587;

        struct ListLook {
            float x, width, size, anchorY;
            bool bottom;  // anchorY is the list's bottom (it grows up), else its centre
            bool panel;
        };

        ListLook LookNow() {
            const float w = Width();
            switch (FamilyNow()) {
            case Family::Skyrim: return {w - 520, 440, 20, 380, false, false};
            case Family::NewVegas: return {w / 2 - 330, 660, 17, 560, true, true};
            default: return {w - 600, 520, 17, 560, true, true};
            }
        }

        struct Rows {
            std::vector<std::string> lines;
            std::vector<float> heights;
            std::size_t first{}, last{};
            float height{};
        };

        // The list's first shown row, kept between frames (render thread only).
        std::size_t g_listFirst = 0;
        // Where the shown rows last drew (render thread only).
        std::vector<ImVec4> g_rows;

        bool RowHovered(std::size_t index, Rect box, std::optional<ImVec2> cursor) {
            g_rows.resize(std::max(g_rows.size(), index + 1));
            g_rows[index] = {box.x, box.y, box.width, box.height};
            return Inside(box, cursor);
        }

        Rows Fit(const View& view, int highlight, float size, float textWidth, float minHeight, float gap, float maxHeight, bool bold = false) {
            Rows rows;
            for (std::size_t i = 0; i < view.options.size(); ++i) {
                const auto& option = view.options[i];
                std::string line = view.numbers ? std::to_string(i + 1) + ". " : std::string{};
                line += CheckTag(option) + option.text;
                rows.lines.push_back(line);
                rows.heights.push_back(std::max(WrappedHeight(size, textWidth, rows.lines.back(), bold), minHeight));
            }
            rows.first = ScrollWindow(rows.heights, gap, maxHeight, highlight, g_listFirst);
            g_listFirst = rows.first;
            rows.height = 0;
            for (rows.last = rows.first; rows.last < rows.lines.size() && (rows.last == rows.first || rows.height + rows.heights[rows.last] + gap <= maxHeight); ++rows.last)
                rows.height += rows.heights[rows.last] + gap;
            return rows;
        }

        int ListFo4(const View& view, int highlight, std::optional<ImVec2> cursor, ImU32 ink) {
            const float width = Width() * kFo4ListShare, x = (Width() - width) / 2, size = 16, row = 24, tick = 4;
            const float iconX = x + 19, textX = x + 35, textWidth = width - 35 - 10;
            const auto rows = Fit(view, highlight, size, textWidth, row, 0, 200);
            const float top = view.bottom ? *view.bottom - rows.height - 12 : 485, bottom = top + 4 + rows.height + 8;
            frames::PanelBacking(x, top, width, bottom - top, ink, true);
            if (!view.speaker.empty()) Text(Width() / 2, top - 23, size, view.speaker, IM_COL32_WHITE, Align::Center, true, width);
            for (const float y : {top, bottom}) Line(x, y, x + width, y, ink, 1.5F);
            for (const float edge : {x, x + width}) {
                Line(edge, top, edge, top + tick, ink, 1.5F);
                Line(edge, bottom, edge, bottom - tick, ink, 1.5F);
            }
            int hovered = -1;
            float y = top + 4;
            for (std::size_t i = rows.first; i < rows.last; ++i) {
                const auto& option = view.options[i];
                const Rect box{x + 7, y, width - 11, rows.heights[i]};
                if (RowHovered(i, box, cursor)) hovered = static_cast<int>(i);
                const auto color = OptionInk(option, view, ink);
                if (static_cast<int>(i) == highlight)
                    kit::Canvas()->AddRect(At(box.x, box.y), At(box.x + box.width, box.y + box.height), color, 0, 0, Px(1.25F));
                OptionIcon(option, view, iconX, y + row / 2, size * 0.9F, color);
                Wrapped(textX, y + (row - size) / 2 - 2, size, textWidth, rows.lines[i], color, false, Align::Left);
                y += rows.heights[i];
            }
            const float mid = x + width / 2;
            if (rows.first > 0) kit::Canvas()->AddTriangleFilled(At(mid - 6, top - 2), At(mid + 6, top - 2), At(mid, top - 8), ink);
            if (rows.last < rows.lines.size()) kit::Canvas()->AddTriangleFilled(At(mid - 6, bottom + 2), At(mid + 6, bottom + 2), At(mid, bottom + 8), ink);
            return hovered;
        }

        int ListFo76(const View& view, int highlight, std::optional<ImVec2> cursor, ImU32 ink) {
            namespace t = fusionui::fo76::theme;
            const auto gold = t::MenuInk(t::Gold);
            constexpr float kPad = 10, kGap = 10, kSize = 16;
            const float width = Width() * kFo76ListShare, x = (Width() - width) / 2, bottom = view.bottom.value_or(652.0F);
            const bool icons = std::ranges::any_of(view.options, [](const Option& option) { return option.icon != Icon::None; });
            const float iconColumn = icons ? 26.0F : 0.0F;
            const float textX = x + 14 + iconColumn, textWidth = width - 28 - iconColumn;
            const auto rows = Fit(view, highlight, kSize, textWidth, kSize + 5, kGap, 200, true);
            const float top = bottom - (2 * kPad + rows.height - kGap);
            frames::Panel(x, top, width, bottom - top, ink);
            int hovered = -1;
            float y = top + kPad;
            for (std::size_t i = rows.first; i < rows.last; ++i) {
                const auto& option = view.options[i];
                const Rect box{x + 6, y - 4, width - 12, rows.heights[i] + 8};
                if (RowHovered(i, box, cursor)) hovered = static_cast<int>(i);
                if (static_cast<int>(i) == highlight)
                    kit::Canvas()->AddRect(At(box.x, box.y), At(box.x + box.width, box.y + box.height), gold, 0, 0, Px(1.5F));
                const auto color = OptionInk(option, view, ink);
                OptionIcon(option, view, x + 14 + 9, y + kSize / 2 + 2, kSize * 0.9F, color);
                Wrapped(textX, y, kSize, textWidth, rows.lines[i], color, true, Align::Left);
                y += rows.heights[i] + kGap;
            }
            const float mid = x + width / 2;
            if (rows.first > 0) kit::Canvas()->AddTriangleFilled(At(mid - 7, top + 1), At(mid + 7, top + 1), At(mid, top - 6), ink);
            if (rows.last < rows.lines.size()) kit::Canvas()->AddTriangleFilled(At(mid - 7, bottom - 1), At(mid + 7, bottom - 1), At(mid, bottom + 6), ink);
            return hovered;
        }

        // dialoguemenu's rows: 587 wide, the last ending at 627, 27 tall and 4 apart, Grotesk 18, in the game's own case.
        int ListStarfield(const View& view, int highlight, std::optional<ImVec2> cursor, ImU32 ink) {
            namespace sf = fusionui::styles::starfield;
            constexpr float kWidth = kStarfieldListWidth, kRow = 26.8F, kGap = 4, kSize = 18;
            const float x = (Width() - kWidth) / 2, bottom = view.bottom.value_or(627.0F);
            const bool icons = std::ranges::any_of(view.options, [](const Option& option) { return option.icon != Icon::None; });
            const float textX = x + 7 + (icons ? 24.0F : 0.0F), textWidth = kWidth - 14 - (icons ? 24.0F : 0.0F);
            const auto rows = Fit(view, highlight, kSize, textWidth, kRow, kGap, 260);
            const float top = bottom - (rows.height - kGap);
            const float em = fusionui::core::styles::FontEm(Family::Starfield, false);
            int hovered = -1;
            float y = top;
            for (std::size_t i = rows.first; i < rows.last; ++i) {
                const auto& option = view.options[i];
                const Rect box{x, y, kWidth, rows.heights[i]};
                if (RowHovered(i, box, cursor)) hovered = static_cast<int>(i);
                const bool lit = static_cast<int>(i) == highlight;
                Box(box.x, box.y, box.width, box.height, lit ? fusionui::uicolors::Color(fusionui::uicolors::Role::Highlight, sf::Ink(sf::kGrey, ink)) : fusionui::modern::theme::SchemeFill(sf::kGlassRow));
                const auto color = lit ? fusionui::uicolors::OnHighlight(sf::kInkOnLight) : OptionInk(option, view, sf::Ink(sf::kWhite, ink));
                OptionIcon(option, view, x + 7 + 9, y + kRow / 2, kSize * 0.8F, color);
                Wrapped(textX, y + (kRow - kSize * em) / 2, kSize, textWidth, rows.lines[i], color, false, Align::Left);
                y += rows.heights[i] + kGap;
            }
            const float mid = x + kWidth / 2;
            if (rows.first > 0) kit::Canvas()->AddTriangleFilled(At(mid - 7, top - 3), At(mid + 7, top - 3), At(mid, top - 10), ink);
            if (rows.last < rows.lines.size()) kit::Canvas()->AddTriangleFilled(At(mid - 7, bottom + 3), At(mid + 7, bottom + 3), At(mid, bottom + 10), ink);
            return hovered;
        }

        int List(const View& view, int highlight, std::optional<ImVec2> cursor, ImU32 ink) {
            if (FamilyNow() == Family::Fallout4) return ListFo4(view, highlight, cursor, ink);
            if (FamilyNow() == Family::Starfield) return ListStarfield(view, highlight, cursor, ink);
            if (FamilyNow() == Family::Fallout76) return ListFo76(view, highlight, cursor, ink);
            auto look = LookNow();
            if (look.bottom) look.anchorY = view.bottom.value_or(look.anchorY);
            constexpr float kPad = 14, kGap = 8, kMaxHeight = 360;
            const float textX = look.x + kPad + 26, textWidth = look.width - 2 * kPad - 26;
            const auto rows = Fit(view, highlight, look.size, textWidth, look.size + 5, kGap, kMaxHeight);
            const auto& lines = rows.lines;
            const auto& heights = rows.heights;
            const std::size_t first = rows.first, last = rows.last;
            const float heading = view.speaker.empty() ? 0.0F : look.size + 16;
            const float height = heading + rows.height + 2 * kPad - kGap;
            const float top = look.bottom ? look.anchorY - height : look.anchorY - height / 2;
            if (look.panel) frames::Panel(look.x, top, look.width, height, ink);
            float y = top + kPad;
            if (!view.speaker.empty()) {
                const auto name = FamilyNow() == Family::Skyrim ? view.speaker : Caption(view.speaker);
                Text(FamilyNow() == Family::Skyrim ? look.x + look.width / 2 : look.x + kPad, y, look.size + 2, name, ink,
                     FamilyNow() == Family::Skyrim ? Align::Center : Align::Left, true, look.width - 2 * kPad);
                y += heading;
            }
            int hovered = -1;
            for (std::size_t i = first; i < last; ++i) {
                const auto& option = view.options[i];
                const Rect row{look.x + kPad - 4, y - 3, look.width - 2 * kPad + 8, heights[i] + 4};
                if (RowHovered(i, row, cursor)) hovered = static_cast<int>(i);
                const bool lit = static_cast<int>(i) == highlight;
                auto color = OptionInk(option, view, ink);
                if (lit) {
                    Highlight(row, color);
                    color = OnHighlight(color);
                } else if (FamilyNow() == Family::Skyrim) {
                    color = Fade(color, 0.7F);
                }
                OptionIcon(option, view, look.x + kPad + 9, y + look.size / 2 + 2, look.size * 0.9F, color);
                Wrapped(textX, y, look.size, textWidth, lines[i], color, false, Align::Left);
                y += heights[i] + kGap;
            }
            const float mid = look.x + look.width / 2;
            if (first > 0) kit::Canvas()->AddTriangleFilled(At(mid - 7, top + 5), At(mid + 7, top + 5), At(mid, top - 2), ink);
            if (last < lines.size()) kit::Canvas()->AddTriangleFilled(At(mid - 7, top + height - 5), At(mid + 7, top + height - 5), At(mid, top + height + 2), ink);
            return hovered;
        }

        // FO4 plays its speech-challenge clip over the wheel and "UISpeechChallengePass".
        void Passed(const View& view, ImU32 ink) {
            constexpr float kShow = 2.2F;
            if (view.passed < 0 || view.passed > kShow) return;
            const float alpha = std::min({1.0F, view.passed * 6, (kShow - view.passed) * 3});
            const std::string words = FamilyNow() == Family::Skyrim      ? fusionhud::i18n::Text("$FusionHUD_Persuaded", "Persuaded")
                                      : FamilyNow() == Family::Starfield ? fusionhud::i18n::Text("$FusionHUD_PersuasionSuccessful", "PERSUASION SUCCESSFUL")
                                      : Classic()                       ? fusionhud::i18n::Text("$FusionHUD_SucceededTag", "[SUCCEEDED]")
                                                                        : fusionhud::i18n::Text("$FusionHUD_Success", "SUCCESS");
            const float y = view.layout == Layout::Wheel ? 612.0F : 120.0F, cx = Width() / 2;
            const float pulse = 1 + 0.25F * std::sin(std::min(view.passed, 0.5F) * std::numbers::pi_v<float> * 2);
            if (FamilyNow() == Family::Fallout4) kit::Canvas()->AddCircle(At(cx, y + 10), Px(26 * pulse), Fade(ink, alpha * 0.6F), 32, Px(2));
            Text(cx, y, 20, words, Fade(Color(view.tints.easy, ink), alpha), Align::Center, true);
        }

        float ListLeft() {
            const float w = Width();
            switch (FamilyNow()) {
            case Family::Fallout4: return w * (1 - kFo4ListShare) / 2;
            case Family::Fallout76: return w * (1 - kFo76ListShare) / 2;
            case Family::Starfield: return (w - kStarfieldListWidth) / 2;
            default: return LookNow().x;
            }
        }

        constexpr float kHistoryPad = 12, kHistorySize = 15, kHistoryRule = 15, kHistoryGap = 9, kHistoryLine = kHistorySize + 5;

        // Left of the options list and above the subtitles and the wheel, at any length of either.
        Rect HistoryBox() {
            constexpr float kMargin = 28, kGap = 24, kMaxWidth = 400, kTop = 140, kBottom = 490;
            return {kMargin, kTop, std::min(kMaxWidth, ListLeft() - kGap - kMargin), kBottom - kTop};
        }

        void HistoryPanel(Rect box, const HistoryView& history, std::span<const float> heights, float scrolled, ImU32 ink) {
            const float x = box.x + kHistoryPad, textWidth = box.width - 2 * kHistoryPad;
            const float top = box.y + kHistoryPad, bottom = box.y + box.height - kHistoryPad;
            const auto speakerInk = FamilyNow() == Family::Fallout76   ? fusionui::fo76::theme::MenuInk(fusionui::fo76::theme::Gold)
                                    : FamilyNow() == Family::Starfield ? fusionui::styles::starfield::Ink(fusionui::styles::starfield::kWhite, ink)
                                                                       : ink;
            frames::Panel(box.x, box.y, box.width, box.height, ink, true);
            float y = bottom + scrolled;
            for (const float height : heights) y -= height;
            const bool older = y < top - 0.5F;
            kit::Canvas()->PushClipRect(At(box.x, top), At(box.x + box.width, bottom), true);
            for (std::size_t i = 0; i < heights.size(); y += heights[i++]) {
                const auto& entry = history.entries[i];
                const auto visible = [&](float lineY) { return lineY + kHistoryLine > top && lineY < bottom; };
                if (entry.Divider()) {
                    const float middle = y + kHistoryRule / 2 - kHistoryGap / 2;
                    if (visible(middle)) Line(x, middle, x + textWidth, middle, Fade(ink, 0.5F), 1.0F);
                    continue;
                }
                if (y + heights[i] <= top || y >= bottom) continue;
                const auto name = FamilyNow() == Family::Skyrim ? entry.speaker : Caption(entry.speaker);
                if (visible(y)) Text(x, y, kHistorySize, name, speakerInk, Align::Left, true, textWidth);
                float lineY = y + kHistorySize + 4;
                WrapLines(kHistorySize, textWidth, entry.text, false, [&](std::string_view line) {
                    if (visible(lineY)) Text(x, lineY, kHistorySize, line, entry.player ? Fade(ink, 0.75F) : ink, Align::Left, false);
                    lineY += kHistoryLine;
                });
            }
            kit::Canvas()->PopClipRect();
            const float mid = box.x + box.width / 2, end = box.y + box.height;
            if (older) kit::Canvas()->AddTriangleFilled(At(mid - 7, box.y + 1), At(mid + 7, box.y + 1), At(mid, box.y - 6), ink);
            if (scrolled > 0.5F) kit::Canvas()->AddTriangleFilled(At(mid - 7, end - 1), At(mid + 7, end - 1), At(mid, end + 6), ink);
        }
    }

    int Draw(const View& view, int highlight, std::optional<ImVec2> cursor) {
        // The player's HUD layout moves and scales the whole box; the hit tests below go through the same stage.
        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Dialogue);
        const auto ink = fusionui::fo76::theme::MenuInk();
        int hovered = -1;
        Shadowed([&] {
            // The overlay is up between lines too; a box with only the speaker's name flashes before the options arrive.
            if (!view.options.empty())
                hovered = view.layout == Layout::Wheel ? Wheel(view, highlight, cursor, ink) : List(view, highlight, cursor, ink);
            Passed(view, ink);
        });
        return hovered;
    }

    std::vector<ImVec4> DrawList(const View& view, int highlight) {
        g_rows.clear();
        Shadowed([&] { List(view, highlight, std::nullopt, fusionui::fo76::theme::MenuInk()); });
        return g_rows;
    }

    bool DrawHistory(const HistoryView& history, history::Scroll& scroll, std::optional<ImVec2> cursor) {
        namespace hud = fusionui::fo4::hud;
        hud::Part part(hud::LayoutId::DialogueHistory);
        hud::Anchor(hud::Edge::Left);
        const auto box = HistoryBox();
        const auto ink = fusionui::fo76::theme::MenuInk();
        constexpr float kHintGap = 14, kHintHeight = 30;
        // The piece scales about the box it drew, so that box stays the same with the panel hidden, shown or scrolled
        // (a line cut off at the top edge still counts whole).
        fusionhud::styles::RecordBox(kit::Canvas(), At(box.x, box.y - 8), At(box.x + box.width, box.y + box.height + kHintGap + kHintHeight));
        bool over = false;
        if (history.shown) {
            std::vector<float> heights;
            for (const auto& entry : history.entries)
                heights.push_back(entry.Divider() ? kHistoryRule
                                                  : kHistorySize + 4 + WrappedHeight(kHistorySize, box.width - 2 * kHistoryPad, entry.text) + kHistoryGap);
            scroll.Update(heights, history.added, history.steps, box.height - 2 * kHistoryPad, ImGui::GetIO().DeltaTime);
            Shadowed([&] { HistoryPanel(box, history, heights, scroll.drawn, ink); });
            over = Inside(box, cursor);
        }
        const auto toggle = history.shown ? fusionhud::i18n::Text("$FusionHUD_HideHistory", "Hide History") : fusionhud::i18n::Text("$FusionHUD_ShowHistory", "Show History");
        const std::array hints{fusionui::fo4::Hint{history.togglePad, history.toggleKey.c_str(), toggle.c_str()}};
        // On screen wherever the player put the panel.
        constexpr float kHintHalf = 100;
        const auto least = hud::ScreenToStage({0, 0}), most = hud::ScreenToStage(ImGui::GetIO().DisplaySize);
        const auto keep = [](float at, float low, float high) { return std::max(low, std::min(at, high)); };
        Hints(hints, keep(box.y + box.height + kHintGap, least.y / Scale() + 8, most.y / Scale() - kHintHeight - 8), ink, false,
              keep(box.x + box.width / 2, least.x / Scale() + kHintHalf, most.x / Scale() - kHintHalf));
        hud::Anchor(hud::Edge::Center);
        return over;
    }

    ImVec2 Centre() {
        fusionui::fo4::hud::Part part(fusionui::fo4::hud::LayoutId::Dialogue);
        const auto stage = kit::CurrentStage();
        return kit::Stage(stage.w / 2, stage.h / 2);
    }
}
