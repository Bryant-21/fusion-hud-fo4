#pragma once
// Overlays on a character's 3D: each is a copy of the skin's shapes, with the pack's material, drawn over them.
#include "looks/core/BodyOverlays.h"

namespace RE {
    class BipedAnim;
    class NiAVObject;
}

namespace fusionhud::looks::body {
    struct ShownOverlay {
        PlacedOverlay placed;
        const Overlay* design;
    };
    // Puts the overlays, lowest first, on the parts the biped has now, in place of those put there before.
    void DrawOverlays(RE::BipedAnim& biped, const std::vector<ShownOverlay>& overlays);
    // Moves, scales and colours those drawn, in place. One that has lost its tint keeps it until the next DrawOverlays.
    void TuneOverlays(RE::BipedAnim& biped, const std::vector<ShownOverlay>& overlays);
    // Until the next DrawOverlays.
    void HideOverlays(RE::NiAVObject& root);
}
