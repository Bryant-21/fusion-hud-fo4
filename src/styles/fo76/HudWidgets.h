#pragma once
#include "styles/fo76/HudDraw.h"
#include "styles/fo76/Hud.h"
#include "core/HudStyles.h"
#include "core/IconRuns.h"
#include "styles/ConditionArt.h"
#include "fusionui/fo76/Markers.h"
#include "fusionui/PadText.h"

#include <span>

namespace fusionui::fo76::hud::draw {
    inline ImU32 Tint(ImU32 color, const Palette& palette) { return theme::SchemeInk(theme::Scheme(), color, palette.hud, theme::Highlight()); }

    inline markers::Inks MarkerInks(const Palette& palette) { return markers::SchemeInks(theme::Scheme(), palette.hud, theme::Highlight()); }
    inline void Marker(markers::Shape shape, float x, float y, float scale, const markers::Inks& inks, float alpha) {
        markers::Draw(fo4::Canvas(), shape, fo4::Stage(x + GroupShift().x, y + GroupShift().y), fo4::Px(scale), inks, alpha);
    }

    inline float KeyCapsWidth(float cap, std::string_view key, std::uint32_t pad) {
        if (!fusionui::core::hud::styles::PadShown(pad)) return CapsWidth(cap, key);
        return fusionui::common::PadGlyphWidth(fo4::Px(cap * 0.7F), pad) / fo4::Px(1.0F);
    }
    inline void KeyCaps(float x, float capTop, float cap, std::string_view key, std::uint32_t pad, ImU32 color, Align align = Align::Left,
                        Fx fx = {}) {
        if (!fusionui::core::hud::styles::PadShown(pad)) return Caps(x, capTop, cap, key, color, false, align, 0.0F, fx);
        const float half = KeyCapsWidth(cap, key, pad) / 2;
        const float cx = align == Align::Center ? x : align == Align::Right ? x - half : x + half;
        Filtered(fx, color, [&](float dx, float dy, ImU32 c) {
            fusionui::common::PadGlyphLayer(fo4::Canvas(), fo4::Stage(cx + dx + GroupShift().x, capTop + cap / 2 + dy + GroupShift().y),
                                            fo4::Px(cap * 0.7F), pad, c, dx || dy);
        });
    }

    inline float KeyCapsWidth(float cap, std::string_view key, std::span<const std::uint32_t> pads) {
        if (pads.empty() || !fusionui::core::hud::styles::PadShown(pads.front())) return CapsWidth(cap, key);
        float width = CapsWidth(cap, "/") * static_cast<float>(pads.size() - 1);
        for (const auto pad : pads) width += KeyCapsWidth(cap, {}, pad);
        return width;
    }
    inline void KeyCaps(float x, float capTop, float cap, std::string_view key, std::span<const std::uint32_t> pads, ImU32 color, Fx fx = {}) {
        if (pads.empty() || !fusionui::core::hud::styles::PadShown(pads.front())) return Caps(x, capTop, cap, key, color, false, Align::Left, 0.0F, fx);
        for (std::size_t i = 0; i < pads.size(); ++i) {
            if (i) {
                Caps(x, capTop, cap, "/", color, false, Align::Left, 0.0F, fx);
                x += CapsWidth(cap, "/");
            }
            KeyCaps(x, capTop, cap, {}, pads[i], color, Align::Left, fx);
            x += KeyCapsWidth(cap, {}, pads[i]);
        }
    }

    // Text with pad buttons in it (fusionui/PadText.h).
    inline float PadCapsWidth(float cap, std::string_view text, bool bold = false) {
        if (text.find(padtext::kMark) == std::string_view::npos) return CapsWidth(cap, text, bold);
        float width = 0;
        for (const auto& run : padtext::Split(text)) width += run.pad == padtext::kNoPad ? CapsWidth(cap, run.text, bold) : KeyCapsWidth(cap, run.text, run.pad);
        return width;
    }
    inline void PadCaps(float x, float capTop, float cap, std::string_view text, ImU32 color, bool bold, Align align, float spacing, Fx fx) {
        if (text.find(padtext::kMark) == std::string_view::npos) return Caps(x, capTop, cap, text, color, bold, align, spacing, fx);
        if (align != Align::Left) x -= PadCapsWidth(cap, text, bold) * (align == Align::Center ? 0.5F : 1.0F);
        for (const auto& run : padtext::Split(text)) {
            if (run.pad == padtext::kNoPad) Caps(x, capTop, cap, run.text, color, bold, Align::Left, 0.0F, fx);
            else KeyCaps(x, capTop, cap, run.text, run.pad, color, Align::Left, fx);
            x += run.pad == padtext::kNoPad ? CapsWidth(cap, run.text, bold) : KeyCapsWidth(cap, run.text, run.pad);
        }
    }

    inline void Runs(const std::vector<IconRun>& runs, int grid, float cx, float cy, float size, ImU32 tint, float alpha, Fx fx = {}) {
        if (grid <= 0) return;
        Filtered(fx, Fade(tint, alpha), [&](float dx, float dy, ImU32 c) {
            fusionui::core::iconruns::DrawGrid(fo4::Canvas(), runs, grid, cx + dx + GroupShift().x, cy + dy + GroupShift().y, size, c, fo4::Stage);
        });
    }

    inline void ConditionArt(const std::vector<IconRun>& art, float condition, float x0, float y0, float x1, float y1, ImU32 tint, float alpha,
                             Fx fx = {}) {
        const auto color = Fade(tint, alpha);
        Filtered(fx, color, [&](float dx, float dy, ImU32 c) {
            const float sx = dx + GroupShift().x, sy = dy + GroupShift().y;
            fusionhud::conditionart::Draw(fo4::Canvas(), art, x0 + sx, y0 + sy, x1 + sx, y1 + sy, condition, c,
                                          c == color ? fusionhud::conditionart::Drained(color) : c, fo4::Stage);
        });
    }

    // Font 24 (cap 17); padding 10 at the ends, 18 between groups, 6 from an icon (21 tall) to its value.
    inline void DetailsRow(float ox, float oy, float s, std::string_view healthText, const std::vector<Resistance>& resistances,
                           ImU32 color, float alpha, Fx fx = kDrop) {
        constexpr float kTextCap = 17, kIcon = 21, kPad = 10, kGap = 18, kIconGap = 6;
        const auto X = [&](float dx) { return ox + dx * s; };
        const auto Y = [&](float dy) { return oy + dy * s; };
        const auto tint = Fade(color, alpha);
        float width = kPad + CapsWidth(kTextCap, healthText) + kPad;
        for (const auto& r : resistances) width += kGap + kIcon + kIconGap + CapsWidth(kTextCap, std::to_string(r.value));
        const float left = -width / 2;
        Panel(X(left), Y(8), X(left + width), Y(37), Fade(kTrack, alpha), Fade(IM_COL32(0, 0, 0, 255), alpha));
        Caps(X(left + kPad), Y(14), kTextCap * s, healthText, tint, false, Align::Left, 0.0F, fx);
        float x = left + kPad + CapsWidth(kTextCap, healthText);
        for (const auto& r : resistances) {
            x += kGap;
            Icon(r.icon, X(x + kIcon / 2), Y(22.5F), kIcon * s, color, alpha, fx);
            x += kIcon + kIconGap;
            Caps(X(x), Y(14), kTextCap * s, std::to_string(r.value), tint, false, Align::Left, 0.0F, fx);
            x += CapsWidth(kTextCap, std::to_string(r.value));
        }
    }
}
