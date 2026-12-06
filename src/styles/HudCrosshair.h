#pragma once
#include "styles/HudWidgets.h"
#include "fusionhud/HudExtras.h"
#include "core/Crosshairs.h"
#include "core/HudAnim.h"

#include <algorithm>
#include <span>
#include <vector>

namespace fusionui::styles::hudDraw {
    // One player of the baked crosshair clips (core ReticlePlayer) for whichever style draws the reticle this frame.
    inline core::hud::ReticleFrame ReticleNow(const Crosshair& crosshair) {
        static core::hud::ReticlePlayer player;
        return player.At(static_cast<int>(crosshair.state), crosshair.spread, ImGui::GetTime());
    }

    // The clip frame's parts as the movie draws them, `unit` pixels per 1080p stage unit about `centre`.
    inline void ReticleParts(ImDrawList* list, ImVec2 centre, float unit, std::span<const core::hud::ReticlePart> parts, ImU32 color) {
        core::hud::ReticlePoly polys[8];
        for (const auto& part : parts)
            for (int i = 0, n = core::hud::ReticlePolys(part, polys); i < n; ++i) {
                const auto& poly = polys[i];
                ImVec2 points[4];
                float area = 0.0F;
                for (int k = 0; k < poly.n; ++k) {
                    points[k] = {centre.x + poly.p[k].x * unit, centre.y + poly.p[k].y * unit};
                    const auto& next = poly.p[(k + 1) % poly.n];
                    area += poly.p[k].x * next.y - next.x * poly.p[k].y;
                }
                // Mirrored parts wind the other way; ImGui's anti-aliased fringe wants clockwise.
                if (area < 0) std::reverse(points, points + poly.n);
                list->AddConvexPolyFilled(points, poly.n, Fade(color, part.alpha));
            }
    }

    inline bool Overridden(const Crosshair& crosshair, int state) {
        return state > 0 && state < static_cast<int>(crosshair.overrides.size()) && !crosshair.overrides[static_cast<std::size_t>(state)].empty();
    }
    // The clip frame's parts whose state keeps the style's own reticle (overridden states draw as pictures).
    inline std::vector<core::hud::ReticlePart> OwnParts(const Crosshair& crosshair, const core::hud::ReticleFrame& now) {
        std::vector<core::hud::ReticlePart> parts;
        for (const auto& part : now.parts)
            if (!Overridden(crosshair, core::hud::ReticlePartState(part, now.from, now.to))) parts.push_back(part);
        return parts;
    }

    // A crosshair's shadow as the style's HUD text carries it: FO4's and Starfield's soft drop, the others' outline.
    // `paint(offset, ink)` draws one copy.
    template <class Paint>
    void StyleShadow(float alpha, Paint&& paint) {
        const auto family = modern::theme::CurrentAppearance().family;
        if (family == modern::theme::Family::Fallout4 || family == modern::theme::Family::Starfield) {
            // Under the FO4 style's GlassShadow the reticle is shaded with the rest of the HUD.
            if (family == modern::theme::Family::Fallout4 && CurrentTextShadow() == TextShadow::None) return;
            paint(ImVec2{Px(1 / 1.5F), Px(1 / 1.5F)}, Fade(kit::Black, alpha));
            return;
        }
        if (ClassicFamily()) {
            const auto halo = ClassicHalo(Fade(fusionui::common::HudColor() | IM_COL32_A_MASK, alpha));
            ClassicShadowTaps([&](float dx, float dy) { paint(ImVec2{Px(dx), Px(dy)}, halo); });
            return;
        }
        for (const auto [dx, dy] : {std::pair{-0.75F, 0.0F}, {0.75F, 0.0F}, {0.0F, -0.75F}, {0.0F, 0.75F}})
            paint(ImVec2{Px(dx), Px(dy)}, Fade(kit::Black, alpha * 0.85F));
    }

    // A crosshair picture of `size` px about `centre`. Cross art keeps its centre still and slides its arms out by
    // `open` px (without `vertical`, its halves apart); any other picture grows by twice `open`. `shadow(paint)`
    // calls paint(offset, ink) for each shadow copy, drawn under the picture.
    template <class Shadow>
    void Picture(ImDrawList* list, ImVec2 centre, float size, float open, ImU32 ink, std::string_view key, Shadow&& shadow,
                 bool vertical = true) {
        const float band = core::hud::ReticleCrossBand(key) * size, still = vertical ? core::hud::ReticleStillCentre(key) * size : 0.0F;
        core::hud::ReticleSlice slices[9];
        const int count = !vertical || band > 0
                              ? (vertical && core::hud::ReticleSpreadsSideways(key)
                                     ? core::hud::ReticleSlicesSideways(band, open, slices, core::hud::ReticleStillFloor(key) * size)
                                     : core::hud::ReticleSlices(band, open, vertical, slices))
                              : 0;
        const auto draw = [&](ImVec2 offset, ImU32 tint) {
            const ImVec2 at{centre.x + offset.x, centre.y + offset.y};
            if (still > 0) {
                // The rest grows round the centre square, which keeps its rest size (the dot never blooms).
                constexpr float reach = 1.0e5F;
                const ImVec2 lo{std::round(at.x - still), std::round(at.y - still)}, hi{std::round(at.x + still), std::round(at.y + still)};
                // The grown copy's own centre is that much larger: cut it out at its grown size, or its rim shows round the rest one.
                const float hole = std::ceil(still * (size + 2 * open) / size);
                const ImVec2 glo{std::round(at.x) - hole, std::round(at.y) - hole}, ghi{std::round(at.x) + hole, std::round(at.y) + hole};
                const ImVec4 outside[] = {{-reach, -reach, reach, glo.y}, {-reach, ghi.y, reach, reach}, {-reach, glo.y, glo.x, ghi.y},
                                          {ghi.x, glo.y, reach, ghi.y}};
                for (const auto& rect : outside) {
                    list->PushClipRect({rect.x, rect.y}, {rect.z, rect.w}, true);
                    crosshairs::Draw(list, at, size + 2 * open, tint, key);
                    list->PopClipRect();
                }
                list->PushClipRect(lo, hi, true);
                crosshairs::Draw(list, at, size, tint, key);
                list->PopClipRect();
                return;
            }
            if (!count) {
                crosshairs::Draw(list, at, size + 2 * open, tint, key);
                return;
            }
            for (int i = 0; i < count; ++i) {
                const auto& slice = slices[i];
                const ImVec2 shifted{at.x + slice.dx, at.y + slice.dy};
                // Whole pixels: the scissor truncates fractions, which slid a still slice's edge onto an arm's fringe.
                list->PushClipRect({std::round(shifted.x + slice.x0), std::round(shifted.y + slice.y0)},
                                   {std::round(shifted.x + slice.x1), std::round(shifted.y + slice.y1)}, true);
                crosshairs::Draw(list, shifted, size, tint, key);
                list->PopClipRect();
            }
        };
        shadow(draw);
        draw({0, 0}, ink);
    }

    // Single-picture reticles: each shape the clip shows is drawn as its state's picture (the state's override, else
    // the style's own), scaled and faded as the clip moves its parts; Standard's opens with the spread.
    // `custom(layer, ink, now)` may draw a layer of the style's own itself (returns true when it did);
    // `shadow(alpha)` returns the shadow functor Picture takes.
    template <class Custom, class Shadow>
    void ReticlePictures(const Crosshair& crosshair, const Palette& palette, float alpha,
                         float size, std::string_view standard, std::string_view dot,
                         std::string_view activate, std::string_view command, Custom&& custom, Shadow&& shadow) {
        Anchor(Edge::Center);
        const auto ink = crosshair.hostile ? palette.hostile : palette.hud;
        const auto now = ReticleNow(crosshair);
        for (const auto& layer : now.layers) {
            const auto state = static_cast<Reticle>(layer.state);
            if (layer.state < 0 || state == Reticle::None || layer.alpha <= 0) continue;
            const float fade = alpha * layer.alpha;
            const bool own = !Overridden(crosshair, layer.state);
            if (own && custom(layer, Fade(ink, fade), now)) continue;
            std::string_view pose = state == Reticle::Dot ? dot : state == Reticle::Activate ? activate
                                  : state == Reticle::Command ? command : standard;
            if (!own) pose = crosshair.overrides[static_cast<std::size_t>(state)];
            // Stage units are 1.5 px of this 720-line canvas.
            const float open = state == Reticle::Standard ? Px(core::hud::ReticleOpen(now.radius) / 1.5F) : 0.0F;
            // A weapon crosshair's fixed part (the sniper's ring) keeps its rest size under the spreading ticks.
            if (const auto fixed = core::hud::ReticleFixedPart(pose); !fixed.empty())
                Picture(kit::Canvas(), At(640, 360), Px(size * layer.grow), 0.0F, Fade(ink, fade), fixed, shadow(fade));
            Picture(kit::Canvas(), At(640, 360), Px(size * layer.grow), open, Fade(ink, fade), pose, shadow(fade));
        }
    }
    template <class Custom>
    void ReticleArt(const Crosshair& crosshair, const Palette& palette, float alpha,
                    float size, std::string_view standard, std::string_view dot,
                    std::string_view activate, std::string_view command, Custom&& custom) {
        ReticlePictures(crosshair, palette, alpha, size, standard, dot, activate, command, custom, [](float fade) {
            return [fade](auto&& paint) { StyleShadow(fade, paint); };
        });
    }
    inline void ReticleArt(const Crosshair& crosshair, const Palette& palette, float alpha,
                           float size, std::string_view standard, std::string_view dot,
                           std::string_view activate, std::string_view command) {
        ReticleArt(crosshair, palette, alpha, size, standard, dot, activate, command,
                   [](const core::hud::ReticleLayer&, ImU32, const core::hud::ReticleFrame&) { return false; });
    }
}
