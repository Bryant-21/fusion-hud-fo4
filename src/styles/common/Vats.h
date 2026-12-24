#pragma once
// The engine keeps the camera, slow motion, targeting, queueing and the scope's reticle.
#include "hud/UiText.h"
#include <imgui.h>

#include <string>
#include <vector>

namespace fusionhud::vats {
    struct Limb {
        ImVec2 at;            // display point, 0..1 of the screen (UpdatePartPositions after its de-overlap)
        std::string name;
        int chance = -1;      // < 0 until SetChanceToHit
        float health = 1.0F;
        int queued = 0;       // shots queued on the part (TargetBracketsInstance frames 1..4)
        bool visible = true;
    };
    struct Resistance {
        std::string icon;  // resist.* key
        std::string text;
        bool immune = false;
    };
    struct Hint {
        std::string key, label;
        bool enabled = true, flashing = false;
    };
    struct View {
        std::vector<Limb> limbs;
        int selected = -1;
        std::vector<Resistance> resistances;  // empty while the stock row is hidden
        std::string level;
        bool playback = false;                // the queue is playing out (ShowPlaybackButtons)
        bool criticalReady = false;
        bool criticalApplied = false;         // ApplyCritical: the critical is spent on this shot
        bool lucky = false;                   // FourLeafInstance: a lucky (free) critical
        std::vector<Hint> hints;
        float age = 0.0F;
    };
    // The AP bar with the queued shots, the critical meter and the target's name and health are the native HUD frame's.
    void Draw(const View& view);

    struct Scope {
        Hint hold{"Alt", fusionhud::i18n::Text("$Hold Breath", "Hold Breath")};
        bool hintShown = true;
        float breath = 1.0F;
        float zoom = 0.0F;
        bool hudAp = false;  // the HUD's AP bar is up, and holding the breath spends AP
    };
    void DrawScope(const Scope& scope);
}
