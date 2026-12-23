#include "styles/common/NumberedCondition.h"
#include "styles/common/HudLoot.h"
#include "styles/common/InventoryParts.h"
#include "styles/HudWidgets.h"
#include "core/InventoryStyles.h"
#include "core/HudStyles.h"
#include "core/HoverCardRules.h"
#include "core/ItemMark.h"
#include "core/QuickLootLayout.h"
#include "fusionhud/QuickLootPlace.h"
#include "hud/UiText.h"

#include <algorithm>
#include <cfloat>
#include <format>
#include <span>

namespace fusionui::styles::inventory {
    namespace {
        using namespace parts;
        namespace rules = core::inventory;

        // FO4's hint glyphs already read "E)"; FO4 shows "E) Take", the other games "[E] Take".
        std::string HintText(std::string_view key, std::string_view label) {
            key = core::hud::styles::HintKey(key);
            return FamilyNow() == Family::Fallout4 ? std::format("{}) {}", key, label) : std::format("[{}] {}", key, label);
        }

        // FO4's container bar writes its labels in capitals; its look-at rows follow it.
        std::string HintLabel(std::string_view label) { return FamilyNow() == Family::Fallout4 ? rules::Upper(label) : std::string(label); }

        float DetailPitch(float lines, float top) { return std::clamp((706 - top) / lines, 17.0F, 23.0F); }

        void DetailCard(std::span<const fusionhud::hovercard::Stat> rows, float condition, float threshold, float x, float top, float width, ImU32 ink) {
            const auto lines = static_cast<float>(rows.size()) + (condition >= 0 ? 1.0F : 0.0F);
            if (lines == 0) return;
            const float pitch = DetailPitch(lines, top);
            if (FamilyNow() == Family::Fallout4) hudDraw::Fo4Shaded(x - 10, top - 6, x + width + 10, top + 4 + pitch * lines, ink);
            frames::Panel(x - 10, top - 6, width + 20, 10 + pitch * lines, ink);
            for (const auto& row : rows) { Stat({row.label, row.value, {}, row.icon}, x, top, width, ink); top += pitch; }
            if (condition < 0) return;
            Text(x, top, 14, fusionhud::i18n::Text("$ItemInfo_CND", "CND"), ink, Align::Left, false);
            if (NumberedCondition(x + 63, top + 8, width - 63, condition, ink, threshold)) return;
            if (threshold <= 0) return Condition(x + 63, top + 8, width - 63, condition, ink);
            Box(x + 63, top + 7, width - 63, 6, Fade(ink, .15F));
            ConditionFill(kit::Canvas(), At(x + 63, top + 7), At(x + width, top + 13), condition, threshold, ink, Fade(ink, .4F));
        }
    }

    void QuickLootPanel(const view::hud::QuickLoot& loot, const view::hud::Palette& palette, float alpha) {
        hudDraw::Anchor(hudDraw::Edge::Center);
        hudDraw::Shadowed([&] {
            const auto ink = hudDraw::Fade(palette.hud, alpha);
            namespace place = fusionhud::quicklootplace;
            const bool below = loot.components == view::hud::LootComponents::Below;
            const auto [x, top, pitch, grown, pageRows] = place::Of(kit::hud::layout::CurrentFamily(), {loot.pageRows, below, loot.iconScale});
            constexpr float kColumn = 44;
            const bool values = std::ranges::any_of(loot.rows, [](const view::hud::LootRow& r) { return r.weight >= 0 || r.value >= 0; });
            const bool weightColumn = values && loot.columns[0], valueColumn = values && loot.columns[1];
            const float shownColumns = static_cast<float>(weightColumn + valueColumn);
            const bool columns = shownColumns > 0;
            const float width = (FamilyNow() == Family::Fallout4 ? 270.0F : 340.0F) + shownColumns * kColumn;
            const float stockPitch = FamilyNow() == Family::Fallout4 ? 30.0F : FamilyNow() == Family::Starfield ? 40.0F : 32.0F;
            const float iconSize = (stockPitch - 8) * loot.iconScale;
            const auto partsIn = [](const view::hud::LootRow& row, float room) {
                return fusionhud::hovercard::Joined(row.components, room, [](const std::string& text) { return TextWidth(12, text, false); });
            };
            const int count = static_cast<int>(loot.rows.size()), visible = std::min(std::max(count, loot.framed ? 1 : 0), pageRows);
            const int first = std::clamp(loot.selected - visible + 1, 0, std::max(0, count - visible));
            float height = 48 + visible * pitch;
            const auto* selected = loot.selected >= 0 && loot.selected < count ? &loot.rows[static_cast<std::size_t>(loot.selected)] : nullptr;
            const auto parts = selected && loot.components == view::hud::LootComponents::Selected
                                   ? fusionhud::hovercard::Joined(selected->components, FLT_MAX, [](const std::string&) { return 0.0F; })
                                   : std::string{};
            if (!parts.empty()) height += WrappedHeight(13, width - 20, parts);
            const bool fo4 = FamilyNow() == Family::Fallout4;
            const float titleRoom = width - 2 * shownColumns * kColumn - (loot.chilled ? 48 : 0);
            const auto title = fusionhud::quicklootlayout::FitTitle(loot.title, titleRoom,
                                                                    [](std::string_view text, float scale) { return TextWidth(20 * scale, text, true); });
            // A smaller title keeps its baseline; a second line goes above it, and the frame grows up to hold it.
            const float titleSize = 20 * title.scale, titleY = top + 20 - titleSize, raised = (titleSize + 5) * static_cast<float>(title.lines.size() - 1);
            // FO4's frame closes under the carry-weight line; its hints sit below it, the other games' inside.
            height += fo4 ? 22.0F : 45.0F;
            if (!loot.framed) {
            } else if (fo4) {
                // ListHeaderAndBracket's BracketPairHolder (hudmenu.swf: UpperBracket_mc over LowerBracket_mc, a bar the
                // list's width with 10-unit end ticks), not the side brackets of FO4's boxed widgets.
                hudDraw::Fo4Shaded(x, top + 32, x + width, top + height, ink);
                Line(x, top + 32, x + width, top + 32, ink);
                Line(x, top + height, x + width, top + height, ink);
                for (const float side : {x + 1, x + width - 1}) {
                    Line(side, top + 32, side, top + 42, ink, 2);
                    Line(side, top + height - 10, side, top + height, ink, 2);
                }
            } else frames::Panel(x - 10, top - 8 - raised, width + 20, height + 8 + raised, ink);
            for (std::size_t i = 0; i < title.lines.size(); ++i)
                Text(x + width / 2, titleY - (titleSize + 5) * static_cast<float>(title.lines.size() - 1 - i), titleSize, title.lines[i], ink, Align::Center,
                     true, titleRoom);
            if (loot.chilled)
                Icon("damage.cold", x + width / 2 + std::min(titleRoom, TextWidth(titleSize, title.lines.back(), true)) / 2 + 14, titleY + titleSize * 0.6F, 17, ink);
            float headingRight = x + width - 8;
            if (valueColumn) {
                Text(headingRight, top + 16, 11, !loot.headings[1].empty() ? loot.headings[1] : fusionhud::i18n::Text("$ItemInfo_VAL", "VAL"), ink,
                     Align::Right, true);
                headingRight -= kColumn;
            }
            if (weightColumn)
                Text(headingRight, top + 16, 11, !loot.headings[0].empty() ? loot.headings[0] : fusionhud::i18n::Text("$ItemInfo_WT", "WT"), ink,
                     Align::Right, true);
            float y = top + (FamilyNow() == Family::Fallout4 ? 36.0F : 40.0F);
            if (loot.dividers && columns)
                for (float c = 1; c <= shownColumns; ++c) {
                    const float line = x + width - 6 - kColumn * c;
                    Line(line, top + 16, line, y + pitch * static_cast<float>(visible), Fade(ink, 0.3F));
                }
            for (int i = first; i < count && i < first + visible; ++i) {
                const auto& row = loot.rows[static_cast<std::size_t>(i)];
                const bool active = i == loot.selected;
                Selection({x, y, width, pitch}, active, true, ink, false);
                const auto color = active && FamilyNow() == Family::Fallout4 ? hudDraw::Fade(uicolors::HighlightInk(ink) == ink ? IM_COL32_BLACK : uicolors::OnHighlight(IM_COL32_BLACK), alpha) : ink;
                float right = x + width - 8;
                if (columns) {
                    const float columnY = hudDraw::TextTop(y, pitch, 14, false);
                    float cell = right;
                    if (valueColumn) {
                        if (row.value >= 0) Text(cell, columnY, 14, std::to_string(row.value), color, Align::Right, false, kColumn - 4);
                        cell -= kColumn;
                    }
                    if (weightColumn && row.weight >= 0) Text(cell, columnY, 14, rules::FormatNumber(row.weight), color, Align::Right, false, kColumn - 4);
                    right -= shownColumns * kColumn + 4;
                }
                const rules::RowFlags flags{false, row.favorite, row.tagged, row.quest, row.setBonus, false, row.locked};
                for (const auto key : rules::TrailingIcons(flags)) {
                    if (key == "item.favorite" && !row.favoriteKey.empty()) {
                        Text(right, hudDraw::TextTop(y, pitch, 11, false), 11, row.favoriteKey, color, Align::Right, false);
                        right -= TextWidth(11, row.favoriteKey, false) + 1;
                    }
                    Icon(key, right - 6, y + pitch / 2, 13, color);
                    right -= 17;
                }
                // Quick loot has no equip square for LeadIcon's padlock: it trails the name with the other flags.
                if (row.locked) { Icon("item.locked", right - 6, y + pitch / 2, 13, color); right -= 17; }
                if (row.better) { Text(right, hudDraw::TextTop(y, pitch, 15, false), 15, "+", color, Align::Right); right -= 15; }
                if (row.rarity) { Box(right - 5, y + 7, 4, pitch - 14, Fade(row.rarity, alpha)); right -= 12; }
                float nameX = x + 6;
                const bool icon = !row.runs.empty() || !row.icon.empty();
                if (icon) {
                    ItemIcon(row.runs, row.icon, nameX + iconSize / 2, y + pitch / 2, iconSize, active ? color : IconInk(row.tint, color));
                    if (row.radBadge) {
                        const float mark = RadMarkSize(iconSize);
                        RadMark(nameX + iconSize - mark / 2, y + pitch / 2 + iconSize / 2 - mark / 2, mark, Fade(row.radBadge, alpha));
                    }
                    nameX += iconSize + 4;
                }
                const float trailingMark = row.radBadge && !icon ? 14.0F : 0.0F;
                const int stars = std::max(0, row.stars);
                const float available = std::max(20.0F, right - nameX - 6 - trailingMark - fusionhud::itemmark::Width({stars, row.unique}, 13.0F));
                const std::string name = row.text + (row.count == 1 ? "" : std::format(" ({})", row.count));
                const float font = FamilyNow() == Family::Fallout4 ? 20.0F : 16.0F;
                const auto under = below ? partsIn(row, right - nameX - 6) : std::string{};
                const float lineHeight = under.empty() ? pitch : pitch - place::kUnder, middle = y + lineHeight / 2;
                if (!under.empty()) Text(nameX, hudDraw::TextTop(y + lineHeight - 3, place::kUnder, 12, false), 12, under, color, Align::Left, false);
                Text(nameX, hudDraw::TextTop(y, lineHeight, font, false), font, name, color, Align::Left, false, available);
                const float badgeX = nameX + 9 + std::min(available, TextWidth(font, name, false));
                Stars(stars, badgeX, middle, 11, color);
                if (row.unique) Icon("item.unique", badgeX + stars * 13.0F, middle, 12, color);
                if (loot.components == view::hud::LootComponents::Inline) {
                    const float partsX = badgeX + stars * 13.0F + (row.unique ? 16.0F : 0.0F) + trailingMark;
                    Text(partsX, hudDraw::TextTop(y, pitch, 12, false), 12, partsIn(row, right - partsX - 6), color, Align::Left, false);
                }
                if (trailingMark > 0) RadMark(badgeX + stars * 13.0F + (row.unique ? 16.0F : 0.0F) + 2, middle, 11, Fade(row.radBadge, alpha));
                if (row.condition >= 0 && row.conditionThreshold > 0) {
                    Box(x + 6, y + pitch - 6, width - 12, 5, Fade(color, .15F));
                    ConditionFill(kit::Canvas(), At(x + 6, y + pitch - 6), At(x + width - 6, y + pitch - 1),
                                  row.condition, row.conditionThreshold, color, Fade(color, .4F));
                } else if (row.condition >= 0) frames::Bar(x + 6, y + pitch - 4, width - 12, 2, row.condition, color);
                y += pitch;
            }
            if (!parts.empty()) y = Wrapped(x + 5, y + 7, 13, width - 10, parts, ink, false, Align::Left);
            const float inset = fo4 ? 6.0F : 0.0F;
            Text(x + width - inset, y + 7, 12, loot.weight, ink, Align::Right, false, width / 3);
            if (loot.searching || !loot.search.empty()) {
                const auto query = loot.search + (loot.searching ? "_" : "");
                Text(x + inset, y + 7, 12, std::vformat(fusionhud::i18n::Text("$FusionHUD_SearchQuery", "SEARCH: {}"), std::make_format_args(query)), ink,
                     Align::Left, false, width / 2);
            }
            const auto hintInk = loot.crime ? hudDraw::Fade(WarningInk(palette), alpha) : ink;
            namespace layout = fusionhud::quicklootlayout;
            if (fo4) {
                // hudmenu.swf's QuickContainer bar: "E)" regular 20, the label bold caps 18, centred under the list.
                std::vector<layout::Widths> widths;
                std::vector<std::pair<std::string, std::string>> texts;
                for (const auto& hint : loot.hints) {
                    texts.emplace_back(std::format("{})", core::hud::styles::HintKey(hint.key)), rules::Upper(hint.label));
                    widths.push_back({hudDraw::KeyWidth(20, texts.back().first, hint.pad), TextWidth(18, texts.back().second, true)});
                }
                const float hintTop = layout::HintTop(top + height);
                const auto placed = layout::Hints(x + width / 2, widths);
                for (std::size_t i = 0; i < placed.size(); ++i) {
                    hudDraw::Key(placed[i].key, hintTop + 4, 20, texts[i].first, loot.hints[i].pad, hintInk);
                    Text(placed[i].label, hintTop + 7.25F, 18, texts[i].second, hintInk, Align::Left, true);
                }
            }
            float hintX = x;
            // Skyrim's panel closes on a double rule 3 units deep; the hints sit above both lines.
            const float hintY = top + height - (FamilyNow() == Family::Skyrim ? 23.0F : 18.0F);
            for (const auto& hint : fo4 ? std::span<const view::hud::QuickLoot::Hint>{} : std::span{loot.hints}) {
                const auto label = HintLabel(hint.label);
                hudDraw::KeyedHint(hintX, hintY, 13, HintText(hint.key, label), label, hint.pad, hintInk, Align::Left, hudDraw::HintBold(),
                                   width / std::max<std::size_t>(1, loot.hints.size()) - 5);
                hintX += width / std::max<std::size_t>(1, loot.hints.size());
            }
            if (!selected) return;
            const auto facts = fusionhud::hovercard::FactsOf(*selected, loot.valuePerWeight);
            if (!loot.statsCard) return;
            DetailCard(fusionhud::hovercard::Rows(true, facts, loot.cardRows), selected->condition, selected->conditionThreshold, x,
                       fo4 ? layout::CardTop(top + height) : top + height + 16, width, ink);
        });
    }

    void ItemHoverDetails(const view::hud::ItemHover& item, const view::hud::Palette& palette, float alpha) {
        hudDraw::Anchor(hudDraw::Edge::Center);
        hudDraw::Shadowed([&] {
            const auto ink = hudDraw::Fade(item.crime ? WarningInk(palette) : palette.hud, alpha);
            const bool skyrim = FamilyNow() == Family::Skyrim;
            const float center = FamilyNow() == Family::Fallout4 ? 893.0F : 640.0F;
            const float y = skyrim ? 435.6F : FamilyNow() == Family::Fallout4 ? 286.0F : 413.0F;
            const float width = FamilyNow() == Family::Fallout4 ? 325.0F : 600.0F;
            const float size = skyrim ? 22.0F : 20.0F;
            const float nameHeight = WrappedHeight(size, width, item.name, true);
            const float subtitleY = skyrim ? std::max(501.65F, y + nameHeight + 29) : y + nameHeight + 29;
            const auto rows = fusionhud::hovercard::Rows(item.statsCard, fusionhud::hovercard::FactsOf(item), item.cardRows);
            const auto lines = static_cast<float>(rows.size()) + (item.condition >= 0 ? 1.0F : 0.0F);
            const float cardWidth = std::min(width, 320.0F), cardTop = subtitleY + 8;
            const float bottomEdge = lines > 0 ? cardTop + 4 + DetailPitch(lines, cardTop) * lines : subtitleY;
            if (FamilyNow() == Family::Starfield) frames::Panel(center - 310, y - 8, 620, bottomEdge - y + 16, ink);
            const float name = std::min(width - 45, TextWidth(size, item.name));
            ItemIcon(item.runs, item.icon, center - name / 2 - 22, y + 12, 22, item.crime ? ink : IconInk(item.tint, ink));
            const float bottom = Wrapped(center, y, size, width, item.name, ink, true, Align::Center);
            Stars(item.stars, center + name / 2 + 12, y + 12, 13, ink);
            const float flagsX = center + name / 2 + 12 + std::max(item.stars, 0) * 15.0F;
            if (item.unique) Icon("item.unique", flagsX, y + 12, 14, ink);
            if (item.tagged) Icon("item.tagged", flagsX + (item.unique ? 17.0F : 0.0F), y + 12, 16, ink);
            const auto framed = [&](const std::string& key, const std::string& action) { return key.empty() ? action : HintText(key, action); };
            const auto padOf = [](const std::string& key, std::uint32_t pad) { return key.empty() ? view::hud::kNoPad : pad; };
            struct Row {
                std::string framed, action;
                std::uint32_t pad;
            };
            const auto action = HintLabel(item.action), secondAction = HintLabel(item.secondAction);
            std::vector<Row> hints{{framed(item.key, action), action, padOf(item.key, item.pad)}};
            if (!item.secondAction.empty()) hints.push_back({framed(item.secondKey, secondAction), secondAction, padOf(item.secondKey, item.secondPad)});
            for (const auto& extra : item.extra) {
                auto extraAction = HintLabel(hudDraw::HintAction(extra));
                hints.push_back({framed(extra.key, extraAction), extraAction, padOf(extra.key, extra.pad)});
            }
            if (hints.size() == 1) {
                hudDraw::KeyedHint(center, bottom + 4, 14, hints[0].framed, hints[0].action, hints[0].pad, ink, Align::Center, hudDraw::HintBold(), width);
            } else {
                constexpr float gap = 20;
                float total = -gap;
                for (const auto& row : hints) total += hudDraw::KeyedHintWidth(14, row.framed, row.action, row.pad, hudDraw::HintBold()) + gap;
                float x = center - total / 2;
                for (const auto& row : hints) {
                    hudDraw::KeyedHint(x, bottom + 4, 14, row.framed, row.action, row.pad, ink, Align::Left, hudDraw::HintBold(), 0);
                    x += hudDraw::KeyedHintWidth(14, row.framed, row.action, row.pad, hudDraw::HintBold()) + gap;
                }
            }
            DetailCard(rows, item.condition, item.conditionThreshold, center - cardWidth / 2, cardTop, cardWidth, ink);
        });
    }
}
