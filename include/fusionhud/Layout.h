#pragma once
#include <cstdint>

namespace fusionhud {
    // Resolve FUSIONHUD_RegisterLayoutV1 at startup. A batch succeeds in full or returns false.
    // Up to 16 entries across all providers. Keys are unique, case-sensitive ASCII [A-Za-z0-9_-], 1..64 bytes.
    // Strings are copied. Supply a localized UTF-8 label and stage bounds within 1920x1080.
    // The callback must remain loaded until exit. Append to the current HUD canvas on the render thread.
    // Draw a sample when preview is true, even if the element is inactive. Do not throw or retain the canvas.
    struct LayoutElementV1 {
        const char* key;
        const char* label;
        float left, top, right, bottom;
        int anchor; // -1 left, 0 center, 1 right
        void (*draw)(bool preview);
    };
    using RegisterLayoutV1 = bool (*)(const LayoutElementV1*, std::uint32_t);
}
