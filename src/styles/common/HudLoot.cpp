#include "styles/common/HudLoot.h"
#include "styles/common/InventoryParts.h"
#include "styles/HudWidgets.h"
#include "core/InventoryStyles.h"
#include "core/HudStyles.h"
#include "core/HoverCardRules.h"
#include "core/ItemMark.h"
#include "core/QuickLootLayout.h"
#include "hud/UiText.h"

#include <algorithm>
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
    }

    void QuickLootPanel(const view::hud::QuickLoot& loot, const view::hud::Palette& palette, float alpha) {
        hudDraw::Anchor(hudDraw::Edge::Center);
        hudDraw::Shadowed([&] {
            const auto ink = hudDraw::Fade(palette.hud, alpha);
            const float x = FamilyNow() == Family::Fallout4 ? 758.0F : FamilyNow() == Family::Skyrim ? 720.0F : 755.0F;
            const float top = FamilyNow() == Family::Fallout4 ? 190.0F : 240.0F;
            constexpr float kColumn = 44;
            const bool columns = std::ranges::any_of(loot.rows, [](const view::hud::LootRow& r) { return r.weight >= 0 || r.value >= 0; });
            const float width = (FamilyNow() == Family::Fallout4 ? 270.0F : 340.0F) + (columns ? 2 * kColumn : 0);
            const float pitch = FamilyNow() == Family::Fallout4 ? 30.0F : FamilyNow() == Family::Starfield ? 40.0F : 32.0F;
            const int count = static_cast<int>(loot.rows.size()), visible = std::min(count, 5);
            const int first = std::clamp(loot.selected - visible + 1, 0, std::max(0, count - visible));
            float height = 48 + visible * pitch;
            const auto* selected = loot.selected >= 0 && loot.selected < count ? &loot.rows[static_cast<std::size_t>(loot.selected)] : nullptr;
            if (selected) height += WrappedHeight(13, width - 20, selected->components);
            const bool fo4 = FamilyNow() == Family::Fallout4;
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
            } else frames::Panel(x - 10, top - 8, width + 20, height + 8, ink);
            Text(x + width / 2, top, 20, loot.title, ink, Align::Center, true, columns ? width - 4 * kColumn : width);
            if (columns) {
                Text(x + width - 8 - kColumn, top + 16, 11, fusionhud::i18n::Text("$ItemInfo_WT", "WT"), ink, Align::Right, true);
                Text(x + width - 8, top + 16, 11, fusionhud::i18n::Text("$ItemInfo_VAL", "VAL"), ink, Align::Right, true);
            }
            float y = top + (FamilyNow() == Family::Fallout4 ? 36.0F : 40.0F);
            for (int i = first; i < count && i < first + visible; ++i) {
                const auto& row = loot.rows[static_cast<std::size_t>(i)];
                const bool active = i == loot.selected;
                Selection({x, y, width, pitch}, active, true, ink, false);
                const auto color = active && FamilyNow() == Family::Fallout4 ? hudDraw::Fade(IM_COL32_BLACK, alpha) : ink;
                float right = x + width - 8;
                if (columns) {
                    const float columnY = hudDraw::TextTop(y, pitch, 14, false);
                    if (row.value >= 0) Text(right, columnY, 14, std::to_string(row.value), color, Align::Right, false, kColumn - 4);
                    if (row.weight >= 0) Text(right - kColumn, columnY, 14, rules::FormatNumber(row.weight), color, Align::Right, false, kColumn - 4);
                    right -= 2 * kColumn + 4;
                }
                const rules::RowFlags flags{false, row.favorite, row.tagged, row.quest, row.setBonus, false, row.locked};
                for (const auto key : rules::TrailingIcons(flags)) { Icon(key, right - 6, y + pitch / 2, 13, color); right -= 17; }
                // Quick loot has no equip square for LeadIcon's padlock: it trails the name with the other flags.
                if (row.locked) { Icon("item.locked", right - 6, y + pitch / 2, 13, color); right -= 17; }
                if (row.better) { Text(right, hudDraw::TextTop(y, pitch, 15, false), 15, "+", color, Align::Right); right -= 15; }
                if (row.rarity) { Box(right - 5, y + 7, 4, pitch - 14, Fade(row.rarity, alpha)); right -= 12; }
                float nameX = x + 6;
                if (!row.runs.empty() || !row.icon.empty()) {
                    const float size = pitch - 8;
                    ItemIcon(row.runs, row.icon, nameX + size / 2, y + pitch / 2, size, active ? color : IconInk(row.tint, color));
                    nameX += size + 4;
                }
                const int stars = std::max(0, row.stars);
                const float available = std::max(20.0F, right - nameX - 6 - fusionhud::itemmark::Width({stars, row.unique}, 13.0F));
                const std::string name = row.text + (row.count == 1 ? "" : std::format(" ({})", row.count));
                const float font = FamilyNow() == Family::Fallout4 ? 20.0F : 16.0F;
                Text(nameX, hudDraw::TextTop(y, pitch, font, false), font, name, color, Align::Left, false, available);
                const float badgeX = nameX + 9 + std::min(available, TextWidth(font, name, false));
                Stars(stars, badgeX, y + pitch / 2, 11, color);
                if (row.unique) Icon("item.unique", badgeX + stars * 13.0F, y + pitch / 2, 12, color);
                if (row.condition >= 0) frames::Bar(x + 6, y + pitch - 4, width - 12, 2, row.condition, color);
                y += pitch;
            }
            if (selected) y = Wrapped(x + 5, y + 7, 13, width - 10, selected->components, ink, false, Align::Left);
            const float inset = fo4 ? 6.0F : 0.0F;
            Text(x + width - inset, y + 7, 12, loot.weight, ink, Align::Right, false, width / 3);
            if (loot.searching || !loot.search.empty()) {
                const auto query = loot.search + (loot.searching ? "_" : "");
                Text(x + inset, y + 7, 12, std::vformat(fusionhud::i18n::Text("$FusionHUD_SearchQuery", "SEARCH: {}"), std::make_format_args(query)), ink,
                     Align::Left, false, width / 2);
            }
            const auto hintInk = loot.crime ? hudDraw::Fade(palette.hostile, alpha) : ink;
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
                hudDraw::KeyedHint(hintX, hintY, 13, HintText(hint.key, hint.label), hint.label, hint.pad, hintInk, Align::Left, false,
                                   width / std::max<std::size_t>(1, loot.hints.size()) - 5);
                hintX += width / std::max<std::size_t>(1, loot.hints.size());
            }
            if (!selected || !fusionhud::hovercard::StatsCardShown(loot.statsCard, selected->weight, selected->value)) return;
            const int lines = (selected->weight >= 0) + (selected->value >= 0) + (selected->condition >= 0);
            float line = fo4 ? layout::CardTop(top + height) : top + height + 16;
            if (fo4) hudDraw::Fo4Shaded(x - 10, line - 6, x + width + 10, line + 4 + 23.0F * static_cast<float>(lines), ink);
            frames::Panel(x - 10, line - 6, width + 20, 10 + 23.0F * static_cast<float>(lines), ink);
            if (selected->weight >= 0) { Stat({fusionhud::i18n::Text("$wt", "Weight"), rules::FormatNumber(selected->weight)}, x, line, width, ink); line += 23; }
            if (selected->value >= 0) { Stat({fusionhud::i18n::Text("$val", "Value"), std::to_string(selected->value), {}, "currency.caps"}, x, line, width, ink); line += 23; }
            if (selected->condition >= 0) {
                Text(x, line, 14, fusionhud::i18n::Text("$ItemInfo_CND", "CND"), ink, Align::Left, false);
                Condition(x + 63, line + 8, width - 63, selected->condition, ink);
            }
        });
    }

    void ItemHoverDetails(const view::hud::ItemHover& item, const view::hud::Palette& palette, float alpha) {
        hudDraw::Anchor(hudDraw::Edge::Center);
        hudDraw::Shadowed([&] {
            const auto ink = hudDraw::Fade(item.crime ? palette.hostile : palette.hud, alpha);
            const bool skyrim = FamilyNow() == Family::Skyrim;
            const float center = FamilyNow() == Family::Fallout4 ? 893.0F : 640.0F;
            const float y = skyrim ? 435.6F : FamilyNow() == Family::Fallout4 ? 286.0F : 413.0F;
            const float width = FamilyNow() == Family::Fallout4 ? 325.0F : 600.0F;
            const float size = skyrim ? 22.0F : 20.0F;
            const float nameHeight = WrappedHeight(size, width, item.name, true);
            const float subtitleY = skyrim ? std::max(501.65F, y + nameHeight + 29) : y + nameHeight + 29;
            const float part = skyrim ? 15.0F : 13.0F, tag = part + 3, pitch = part + 5;
            const auto partWidth = [&](const std::string& text) { return TextWidth(part, text, false); };
            const auto lines = fusionhud::hovercard::Lines(item.components, width, tag, partWidth(", "), partWidth);
            const bool card = fusionhud::hovercard::StatsCardShown(item.statsCard, item.weight, item.value, item.condition, item.damage, item.armor);
            const auto rows = card ? fusionhud::hovercard::Stats(item.damage, item.armor, item.weight, item.value)
                                             : std::vector<fusionhud::hovercard::Stat>{};
            const int statLines = static_cast<int>(rows.size()) + (card && item.condition >= 0);
            const float partsBottom = subtitleY + pitch * static_cast<float>(lines.size());
            const float cardWidth = std::min(width, 320.0F), cardTop = partsBottom + 8;
            const float bottomEdge = statLines ? cardTop + 4 + 23.0F * static_cast<float>(statLines) : partsBottom;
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
            std::vector<Row> hints{{framed(item.key, item.action), item.action, padOf(item.key, item.pad)}};
            if (!item.secondAction.empty()) hints.push_back({framed(item.secondKey, item.secondAction), item.secondAction, padOf(item.secondKey, item.secondPad)});
            for (const auto& extra : item.extra) {
                auto action = hudDraw::HintAction(extra);
                hints.push_back({framed(extra.key, action), action, padOf(extra.key, extra.pad)});
            }
            if (hints.size() == 1) {
                hudDraw::KeyedHint(center, bottom + 4, 14, hints[0].framed, hints[0].action, hints[0].pad, ink, Align::Center, false, width);
            } else {
                constexpr float gap = 20;
                float total = -gap;
                for (const auto& row : hints) total += hudDraw::KeyedHintWidth(14, row.framed, row.action, row.pad, false) + gap;
                float x = center - total / 2;
                for (const auto& row : hints) {
                    hudDraw::KeyedHint(x, bottom + 4, 14, row.framed, row.action, row.pad, ink, Align::Left, false, 0);
                    x += hudDraw::KeyedHintWidth(14, row.framed, row.action, row.pad, false) + gap;
                }
            }
            const auto partInk = Fade(ink, 0.8F);
            float lineY = subtitleY;
            for (const auto& line : lines) {
                float total = 0;
                for (std::size_t i = 0; i < line.size(); ++i) {
                    const auto& component = item.components[line[i]];
                    total += (i ? partWidth(", ") : 0) + partWidth(fusionhud::hovercard::Label(component)) + (component.tagged ? tag : 0);
                }
                float x = center - total / 2;
                for (std::size_t i = 0; i < line.size(); ++i) {
                    const auto& component = item.components[line[i]];
                    const auto label = (i ? ", " : "") + fusionhud::hovercard::Label(component);
                    Text(x, lineY, part, label, partInk, Align::Left, false);
                    x += partWidth(label);
                    if (component.tagged) { Icon("item.tagged", x + tag / 2, lineY + part * 0.6F, part, partInk); x += tag; }
                }
                lineY += pitch;
            }
            if (!statLines) return;
            const float left = center - cardWidth / 2;
            float line = cardTop;
            if (FamilyNow() == Family::Fallout4) hudDraw::Fo4Shaded(left - 10, line - 6, left + cardWidth + 10, line + 4 + 23.0F * static_cast<float>(statLines), ink);
            frames::Panel(left - 10, line - 6, cardWidth + 20, 10 + 23.0F * static_cast<float>(statLines), ink);
            for (const auto& row : rows) { Stat({row.label, row.value, {}, row.icon}, left, line, cardWidth, ink); line += 23; }
            if (item.condition >= 0) {
                Text(left, line, 14, fusionhud::i18n::Text("$ItemInfo_CND", "CND"), ink, Align::Left, false);
                Condition(left + 63, line + 8, cardWidth - 63, item.condition, ink);
            }
        });
    }
}
