#pragma once
// FO4 quick loot's button hints as hudmenu.swf's QuickContainer places its BSButtonHintBar: 10 units under the
// bracket frame, centred on the list, each "E) TAKE" padded as fo4::HintBarStyle pads it (no brackets, no shade).
#include <span>
#include <vector>

namespace fusionhud::quicklootlayout {
    inline constexpr float kHintGap = 10, kHintHeight = 32, kKeyPad = 2, kKeyGap = 4, kTailPad = 4, kSpacing = 20,
                           kCardGap = 16;

    struct Widths {
        float key{}, label{};
    };
    struct Hint {
        float key{}, label{}, right{};
    };

    inline std::vector<Hint> Hints(float center, std::span<const Widths> widths) {
        float total = widths.empty() ? 0 : kSpacing * static_cast<float>(widths.size() - 1);
        for (const auto& w : widths) total += kKeyPad + w.key + kKeyGap + w.label + kTailPad;
        std::vector<Hint> hints;
        float x = center - total / 2;
        for (const auto& w : widths) {
            const float key = x + kKeyPad, label = key + w.key + kKeyGap, right = label + w.label + kTailPad;
            hints.push_back({key, label, right});
            x = right + kSpacing;
        }
        return hints;
    }

    inline float HintTop(float frameBottom) { return frameBottom + kHintGap; }
    inline float CardTop(float frameBottom) { return HintTop(frameBottom) + kHintHeight + kCardGap; }
}
