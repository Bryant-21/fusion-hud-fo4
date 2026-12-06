#pragma once
// The stations draw the item through the "WorkbenchItem3D" Interface3D renderer. Post effect 4 (ModMenu) renders the
// VATS mask, draws the model in render mode 24 and gamma-writes it into render target 37, then runs
// ImageSpaceEffectModMenu, whose composite pixel shader (ISModMenuGlow) replaces every masked pixel with the highlight
// colour shading and takes its alpha from the G-buffer normals, never from target 37. No constant keeps the model under
// the mask, so that effect cannot be an outline alone. Post effect 0 draws the model in render mode 0 and gamma-writes it
// straight to the output target, alpha included: the model exactly as it is.
//   none    = post effect 0 held on the renderer.
//   stencil = post effect 0 too, plus the renderer's own VATS highlight (highlight effect 1 + highlight offscreen): the
//             engine renders the VATS mask, then RenderEffect(EFFECT_VATS_TARGET, output, output) in place. That call is
//             replaced by Copy(output -> 37) and the VATS target from 37 into the output, with burst -2 and brightness 1:
//             max(image, mask edge * colour) in the HUD colour, alpha = the model's. The fill term is * (1 + 0.5 * burst).
#include <cmath>
#include <cstdint>
#include <string_view>

namespace fusionhud::inspect::core {
    enum class Highlight : std::uint8_t { Stencil, Vanilla, None };

    constexpr Highlight ParseHighlight(std::string_view word) {
        if (word == "vanilla") return Highlight::Vanilla;
        if (word == "none") return Highlight::None;
        return Highlight::Stencil;
    }

    inline constexpr std::int32_t kPostEffectNone = 0;   // Interface3D::PostEffect
    inline constexpr std::int32_t kHighlightVats = 1;    // Interface3D::HighlightEffect
    inline constexpr int kModelImageTarget = 37;         // the RGBA8 target post effect 4 gamma-writes the model into
    inline constexpr float kOutlineWidth = 2.0F;  // stencil: the outline kernel's tap spacing, in texels of the VATS target

    // The renderer's post effect for `style`: none and stencil hold it at 0 and keep the engine's value in `held`.
    constexpr std::int32_t HoldPostEffect(Highlight style, std::int32_t current, std::int32_t& held) {
        if (style != Highlight::Vanilla) {
            if (current != kPostEffectNone) held = current;
            return kPostEffectNone;
        }
        const auto engine = current == kPostEffectNone && held != kPostEffectNone ? held : current;
        held = kPostEffectNone;
        return engine;
    }

    // RenderMask only redraws the mask while some geometry carries a VATS flag; otherwise the last mask would stay.
    constexpr bool DrawsOutline(Highlight style, bool partMarked) { return style == Highlight::Stencil && partMarked; }

    // ImageSpaceEffectVatsTarget row 1.
    struct VatsRow1 {
        float burst;
        float vscan;
        float brightness;
        float scanlineFrequency;
    };

    constexpr VatsRow1 OutlineOnly(VatsRow1 row) {
        row.burst = -2.0F;
        row.brightness = 1.0F;
        return row;
    }

    // The ModMenu effect raises its colours to 2.2 before writing them to this target, so the HUD colour does too.
    inline float LinearChannel(std::uint8_t channel) { return std::pow(channel / 255.0F, 2.2F); }
}
