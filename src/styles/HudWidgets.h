#pragma once
// HUD-only pieces on top of the shared hudDraw kit (the kit itself also draws the common-style menus).
#include "styles/Frames.h"
#include "styles/HudDraw.h"
#include "fusionhud/Hud.h"
#include "core/HudStyles.h"
#include "core/StyleMarkers.h"
#include "core/OverlayStyles.h"
#include "core/FrameBacking.h"
#include "core/IconRuns.h"
#include "styles/BarDirection.h"
#include "styles/ConditionArt.h"
#include "fusionui/Icons.h"
#include "hud/UiText.h"
#include "hud/HudRules.h"

#include <format>
#include <span>

namespace fusionui::styles::hudDraw {
    using namespace fusionui::screens::hud;
    using core::hud::styles::AreaCaptionAlpha;

    // A provider's rollover hint as styles without a key ring label it: a hold reads "Hold <action>".
    inline std::string HintAction(const RolloverHint& hint) {
        return hint.progress < 0 ? hint.action : fusionhud::i18n::Text("$FusionHUD_HoldHint", "Hold") + " " + hint.action;
    }

    // A hint's key at text size `size`, top-left at (x, top): the pad glyph (core::hud::styles::PadShown), else `text`.
    inline float KeyWidth(float size, std::string_view text, std::uint32_t pad) {
        return core::hud::styles::PadShown(pad) ? common::PadGlyphWidth(Px(size * 0.6F), pad) / Px(1) : TextWidth(size, text, false);
    }
    inline void Key(float x, float top, float size, std::string_view text, std::uint32_t pad, ImU32 ink) {
        if (!core::hud::styles::PadShown(pad)) return Text(x, top, size, text, ink, Align::Left, false);
        const float cx = x + KeyWidth(size, text, pad) / 2, cy = top + size * 0.6F;
        TextShadowed(ink, [&](float dx, float dy, ImU32 c) { common::PadGlyphLayer(kit::Canvas(), At(cx + dx, cy + dy), Px(size * 0.6F), pad, c, dx || dy); });
    }
    // A key naming several buttons (hintbar::NamedPads: "Xenon_L1 / Xenon_R1"): their glyphs split by "/"; else `text`.
    inline float KeyWidth(float size, std::string_view text, std::span<const std::uint32_t> pads) {
        if (pads.empty() || !core::hud::styles::PadShown(pads.front())) return TextWidth(size, text, false);
        float width = TextWidth(size, "/", false) * static_cast<float>(pads.size() - 1);
        for (const auto pad : pads) width += KeyWidth(size, {}, pad);
        return width;
    }
    inline void Key(float x, float top, float size, std::string_view text, std::span<const std::uint32_t> pads, ImU32 ink) {
        if (pads.empty() || !core::hud::styles::PadShown(pads.front())) return Text(x, top, size, text, ink, Align::Left, false);
        for (std::size_t i = 0; i < pads.size(); ++i) {
            if (i) {
                Text(x, top, size, "/", ink, Align::Left, false);
                x += TextWidth(size, "/", false);
            }
            Key(x, top, size, {}, pads[i], ink);
            x += KeyWidth(size, {}, pads[i]);
        }
    }
    inline float KeyedHintWidth(float size, std::string_view framed, std::string_view label, std::uint32_t pad, bool bold) {
        if (!core::hud::styles::PadShown(pad)) return TextWidth(size, framed, bold);
        return KeyWidth(size, {}, pad) + size * 0.35F + TextWidth(size, label, bold);
    }
    // A one-line hint ("[E] Take"), left at x or centred on it; on a pad its glyph then `label` replace `framed`.
    inline void KeyedHint(float x, float top, float size, std::string_view framed, std::string_view label, std::uint32_t pad, ImU32 ink,
                          Align align, bool bold, float fit) {
        if (!core::hud::styles::PadShown(pad)) return Text(x, top, size, framed, ink, align, bold, fit);
        const float key = KeyWidth(size, {}, pad), gap = size * 0.35F;
        const float natural = TextWidth(size, label, bold);
        const float labelWidth = fit > 0 ? std::min(natural, std::max(1.0F, fit - key - gap)) : natural;
        const float left = align == Align::Center ? x - (key + gap + labelWidth) / 2 : x;
        Key(left, top, size, {}, pad, ink);
        Text(left + key + gap, top, size, label, ink, Align::Left, bold, labelWidth);
    }
    // Key-hint labels draw in the style's heavy face: its bold one, except Starfield's, whose bold slot is a light display face.
    inline bool HintBold() { return modern::theme::CurrentAppearance().family != modern::theme::Family::Starfield; }

    // The rollover's hints in one row centred on x, "[KEY] Action" each (Skyrim, Pip-Boy 3000): FO4's activation, its
    // second hint, then a provider's. A lone hint keeps the single-hint fit.
    inline void RolloverHintRow(const Hold& hold, float x, float top, float size, ImU32 ink, float fit) {
        struct Row {
            std::string framed, action;
            std::uint32_t pad;
        };
        std::vector<Row> rows;
        const auto add = [&](std::string_view key, std::string action, std::uint32_t pad) {
            rows.push_back({std::format("[{}] {}", core::hud::styles::HintKey(key), action), std::move(action), pad});
        };
        add(hold.key, hold.action, hold.pad);
        if (!hold.secondAction.empty()) add(hold.secondKey, hold.secondAction, hold.secondPad);
        for (const auto& extra : hold.extra) add(extra.key, HintAction(extra), extra.pad);
        if (rows.size() == 1) return KeyedHint(x, top, size, rows[0].framed, rows[0].action, rows[0].pad, ink, Align::Center, true, fit);
        float width = -size;
        for (const auto& row : rows) width += KeyedHintWidth(size, row.framed, row.action, row.pad, true) + size;
        float left = x - width / 2;
        for (const auto& row : rows) {
            KeyedHint(left, top, size, row.framed, row.action, row.pad, ink, Align::Left, true, 0);
            left += KeyedHintWidth(size, row.framed, row.action, row.pad, true) + size;
        }
    }

    // Game styles resolve compass.* aliases. Map and provider icons live in separate atlases.
    inline void MarkerIcon(std::string_view key, float x, float y, float size, ImU32 color) {
        if (key.starts_with("compass.")) Icon(key, x, y, size, color);
        else icons::Draw(kit::Canvas(), key, At(x, y), Px(size), color);
    }

    // Health numbers and resistances on one line, top-left at (left, top): Starfield's compact enemy tag.
    inline void CompactDetailRow(float left, float top, float size, std::string_view healthText, const std::vector<Resistance>& resistances,
                                 ImU32 ink) {
        std::vector<float> widths;
        for (const auto& r : resistances) widths.push_back(TextWidth(size, std::to_string(r.value)));
        const auto row = core::hud::styles::PackDetailRow(left, TextWidth(size, healthText), widths, size * 1.1F, size * 0.7F);
        Text(left, top, size, healthText, ink);
        for (std::size_t i = 0; i < resistances.size(); ++i) {
            Icon(resistances[i].icon, row.resistances[i].iconCentre, top + size * 0.6F, size * 1.1F, ink);
            Text(row.resistances[i].valueX, top, size, std::to_string(resistances[i].value), ink);
        }
    }

    using core::hud::styles::NoticeGroup;
    inline void ReserveNotice(float bottom, NoticeGroup group = NoticeGroup::Notices) {
        common::ContextSlot<core::hud::styles::NoticeReservations>().Reserve(ImGui::GetFrameCount(), bottom, group);
    }
    inline float NoticeTop(float preferred, NoticeGroup group = NoticeGroup::Notices) {
        return common::ContextSlot<core::hud::styles::NoticeReservations>().Top(ImGui::GetFrameCount(), preferred, group);
    }
    inline float BelowClock(bool right, float preferred) {
        return common::ContextSlot<core::hud::styles::ClockReservation>().Below(ImGui::GetFrameCount(), right, preferred);
    }
    // Kept in screen pixels: the card's part and the notice's part can sit under different transforms (4:3, a moved part).
    inline void NoticeCard(float top, float right, float bottom) {
        const auto pixel = At(right, top);
        common::ContextSlot<core::hud::styles::NoticeReservations>().Card(ImGui::GetFrameCount(), pixel.y, pixel.x, At(right, bottom).y);
    }
    inline std::optional<std::array<float, 3>> NoticeCardNow() {
        const auto card = common::ContextSlot<core::hud::styles::NoticeReservations>().CardNow(ImGui::GetFrameCount());
        if (!card) return std::nullopt;
        const auto stage = kit::hud::ScreenToStage({(*card)[1], (*card)[0]});
        const auto bottom = kit::hud::ScreenToStage({(*card)[1], (*card)[2]});
        return std::array{stage.y / Scale(), stage.x / Scale(), bottom.y / Scale()};
    }
    // The art plays centred in its card, so a notice beside it centres its own block on the card (never above its top).
    inline float BesideNoticeCard(const std::array<float, 3>& card, float blockHeight) {
        return std::max(card[0], (card[0] + card[2] - blockHeight) / 2);
    }
    // Leaves this screen box (pixels) to the game's animated level-up Vault Boy.
    inline void MarkLevelUpMovie(ImVec2 min, ImVec2 max) {
        common::ContextSlot<core::hud::styles::LevelUpMovieSlot>() = {ImGui::GetFrameCount(), {min.x, min.y, max.x, max.y}};
    }
    inline void Weapon(const Right& right, float x, float y, float size, ImU32 color) {
        TextShadowed(color, [&](float dx, float dy, ImU32 ink) {
            if (right.weaponRuns.empty()) return Icon(right.weaponIcon, x + dx, y + dy, size, ink);
            core::iconruns::DrawGrid(kit::Canvas(), right.weaponRuns, right.weaponRunsGrid, x + dx, y + dy, size, ink, [](float px, float py) { return At(px, py); });
        });
    }
    // The grenade counter's icon: the equipped thrown weapon's runtime render, else the style's own glyph.
    inline void ExplosiveIcon(const Right& right, float x, float y, float size, ImU32 ink) {
        if (right.explosiveRuns.empty()) return Icon(right.explosiveIcon, x, y, size, ink);
        core::iconruns::DrawGrid(kit::Canvas(), right.explosiveRuns, right.explosiveRunsGrid, x, y, size, ink, [](float px, float py) { return At(px, py); });
    }
    // [WeaponCondition] sStyle "weapon": a hand's condition art (ConditionSpan::art) in its meter's box, under the style's
    // text shadow.
    inline void ConditionArt(const std::vector<IconRun>& art, float condition, float x0, float y0, float x1, float y1, ImU32 color) {
        TextShadowed(color, [&](float dx, float dy, ImU32 ink) {
            fusionhud::conditionart::Draw(kit::Canvas(), art, x0 + dx, y0 + dy, x1 + dx, y1 + dy, condition, ink,
                                          ink == color ? fusionhud::conditionart::Drained(color) : ink, [](float px, float py) { return At(px, py); });
        });
    }
    // FO4's BSUIComponent bUseShadedBackground (core::framebacking::Fo4Shade); it goes on the background list so the
    // glass shadow does not outline it.
    inline void Fo4Shaded(float x0, float y0, float x1, float y1, ImU32 ink, float strength = 1.0F) {
        auto shade = modern::theme::SchemeFill(core::framebacking::Fo4Shade(ink));
        const auto alpha = static_cast<ImU32>(static_cast<float>(shade >> IM_COL32_A_SHIFT) * strength + 0.5F);
        shade = (shade & ~IM_COL32_A_MASK) | (alpha << IM_COL32_A_SHIFT);
        ImGui::GetBackgroundDrawList()->AddRectFilled(At(x0, y0), At(x1, y1), shade);
    }
    // ... with bShowBrackets ("horizontal", frames::Fo4Brackets) round the box (the caller inflates the bounds by
    // bracketPadding).
    inline void Fo4BracketBox(float x0, float y0, float x1, float y1, ImU32 ink) {
        Fo4Shaded(x0, y0, x1, y1, ink);
        frames::Fo4Brackets(x0, y0, x1, y1, ink);
    }
    // Damage-over-time icons (bDotIcons): `size` icons from x, `step` apart (a negative step runs left), centred on cy.
    inline void DotRow(const std::vector<std::string>& keys, float x, float cy, float size, float step, ImU32 ink) {
        for (const auto& key : keys) {
            Icon(key, x + (step < 0 ? -size : size) / 2, cy, size, ink);
            x += step;
        }
    }
    // Each game keeps its own quest art; miscellaneous quests draw it smaller and fainter.
    inline float QuestIconScale(const Quest& quest) { return quest.main || quest.side || quest.event ? 1.0F : 0.7F; }
    inline ImU32 QuestIconInk(const Quest& quest, ImU32 ink) { return quest.main || quest.side || quest.event ? ink : Fade(ink, 0.6F); }
    inline void QuestMark(const Quest& quest, float x, float y, float size, ImU32 ink, float angle = 0) {
        const auto family = modern::theme::CurrentAppearance().family;
        icons::Draw(kit::Canvas(), quest_markers::ListKey(family, quest.main), At(x, y), Px(size * QuestIconScale(quest)), QuestIconInk(quest, ink), 1.0F,
                    false, angle);
    }
    // The player's own map marker in the looks that draw it from art (Fallout 4 and 76 draw theirs as shapes).
    inline std::string_view PinArt(modern::theme::Family family) {
        using F = modern::theme::Family;
        return family == F::Skyrim ? "skyrim.tales.pin" : family == F::Starfield ? "starfield.map.marker.plot"
             : family == F::Fallout3 || family == F::NewVegas ? "fnv.mark.pin" : "";
    }
    inline std::string_view CompassMarkKey(const CompassMarker& marker) {
        if (marker.frame == "PlayerSet") return PinArt(modern::theme::CurrentAppearance().family);
        return quest_markers::Key(modern::theme::CurrentAppearance().family, fusionhud::core::stylemarkers::Compass(marker));
    }
    // A finished row reads as such: done rows dimmed, failed ones in the warning ink.
    inline ImU32 ObjectiveInk(const Objective& objective, ImU32 ink, ImU32 warning) {
        return objective.state == ObjectiveState::Failed ? Fade(warning, static_cast<float>(ink >> IM_COL32_A_SHIFT) / 255) :
               objective.state == ObjectiveState::Completed ? Fade(ink, 0.55F) : ink;
    }
    // "TIME REMAINING - mm:ss" under a timed quest's title, in the warning ink for its last minute; returns the y under it.
    inline float QuestTimer(float x, float y, float size, float width, float seconds, ImU32 ink, ImU32 warning, Align align, bool bold = false) {
        if (seconds < 0) return y;
        const auto color = fusionhud::questtracker::TimerCritical(seconds) ? Fade(warning, static_cast<float>(ink >> IM_COL32_A_SHIFT) / 255) : ink;
        return Wrapped(x, y, size, width, fusionhud::hudrules::TimeRemaining(seconds), color, bold, align);
    }
    // An objective's meter, `width` wide from x (Align::Right: ending at x): its end labels over a thin bar, a two-way bar
    // filled from a centre tick. Returns its height, 0 without one.
    inline float ObjectiveMeter(float x, float y, float width, float size, const Objective& objective, ImU32 ink, Align align) {
        if (objective.progress < 0) return 0;
        const float left = align == Align::Right ? x - width : x, label = size * 0.75F;
        // ObjectiveMeterHeight follows this layout.
        float top = y + 2;
        if (!objective.left.empty() || !objective.right.empty()) {
            Text(left, top, label, objective.left, ink, Align::Left, false, width / 2 - 2);
            Text(left + width, top, label, objective.right, ink, Align::Right, false, width / 2 - 2);
            top += label + 3;
        }
        const auto [from, to] = fusionhud::questtracker::MeterSpan(objective.progress, objective.twoWay);
        Box(left, top, width, 4, Fade(ink, 0.25F));
        Box(left + width * from, top, width * (to - from), 4, ink);
        if (objective.twoWay) Box(left + width / 2 - 0.5F, top - 2, 1, 8, ink);
        return top + 8 - y;
    }
    inline float ObjectiveMeterHeight(const Objective& objective, float size) {
        return objective.progress < 0 ? 0 : 10 + (objective.left.empty() && objective.right.empty() ? 0 : size * 0.75F + 3);
    }
    // One objective row: its labels and text wrapped at `width`, its alert pulsing under it, then its meter. Returns
    // the y under it.
    inline float ObjectiveRow(float x, float y, float size, float width, const Objective& objective, ImU32 ink, ImU32 warning, Align align,
                              bool bold = false) {
        y = Wrapped(x, y, size, width, fusionhud::hudrules::ObjectiveLine(objective), ObjectiveInk(objective, ink, warning), bold, align);
        if (!objective.alert.empty())
            y = Wrapped(x, y, size * 0.85F, width, objective.alert, Fade(warning, fusionhud::hudrules::AlertPulse(ImGui::GetTime()) *
                                                                                   static_cast<float>(ink >> IM_COL32_A_SHIFT) / 255), true, align);
        return y + ObjectiveMeter(x, y, std::min(width, 180.0F), size, objective, ink, align);
    }
    // The vehicle bar's icon (Health::vehicle, Enemy::vehicle), `size` across and centred on (x, y).
    inline void Vehicle(float x, float y, float size, ImU32 ink, VehicleArt art = VehicleArt::Wheel) {
        VehicleIcon(kit::Canvas(), [](float px, float py) { return At(px, py); }, x, y, size, ink, art);
    }
    // The needs readouts (Right::readouts): icon and number pairs in a row from x, centred on cy, the icons a little
    // taller than the text. A step puts each pair in a column that wide, lined up with the meters beside them; without
    // one they follow each other. Returns the row's width; draw = false only measures it.
    inline float Readouts(std::span<const Readout> rows, float x, float cy, float size, ImU32 ink, bool bold = false, bool draw = true,
                          float step = 0) {
        const float icon = size * 1.2F, x0 = x;
        for (std::size_t i = 0; i < rows.size(); ++i) {
            const auto& row = rows[i];
            if (step > 0) x = x0 + step * static_cast<float>(i);
            else if (i > 0) x += size * 0.7F;
            if (draw) Icon(row.icon, x + icon / 2, cy, icon, ink);
            x += icon + size * 0.25F;
            if (draw) Text(x, cy - size * 0.6F, size, row.text, ink, Align::Left, bold);
            x += TextWidth(size, row.text, bold);
        }
        return x - x0;
    }
    inline void Needs(std::string_view key, float value, float x, float y, ImU32 color) {
        if (value < 0) return;
        Icon(key, x, y, 20, color);
        const bars::Mirror mirror;
        Meter(x + 15, y - 2, 43, 4, value, color);
    }
}
