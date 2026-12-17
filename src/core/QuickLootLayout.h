#pragma once
// FO4 quick loot's button hints as hudmenu.swf's QuickContainer places its BSButtonHintBar: 10 units under the
// bracket frame, centred on the list, each "E) TAKE" padded as fo4::HintBarStyle pads it (no brackets, no shade).
#include "core/LineBreak.h"

#include <span>
#include <string>
#include <string_view>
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

    // A container's name in its title room: whole at full size, else shrunk to no less than kSmallest, else two
    // lines at kSmallest, the second ending in "..." only when even those do not hold it. The styles stack extra
    // lines upward, so nothing under the title moves.
    inline constexpr float kSmallest = 0.8F;
    struct Title {
        float scale = 1;
        std::vector<std::string> lines;
    };
    // `measure(text, scale)`: the drawn width of `text` at `scale` of the title's size.
    template <class Measure>
    Title FitTitle(std::string_view text, float room, Measure&& measure) {
        const float natural = measure(text, 1.0F);
        if (natural <= room) return {1, {std::string(text)}};
        if (const float scale = room / natural; scale >= kSmallest) return {scale, {std::string(text)}};
        const auto width = [&](const char* a, const char* b) { return measure(std::string_view(a, static_cast<std::size_t>(b - a)), kSmallest); };
        const auto parts = fusionui::core::linebreak::Lines(text, room, width);
        Title title{kSmallest, {std::string(parts[0])}};
        if (parts.size() == 1) return title;
        std::string rest(parts[1].data(), text.data() + text.size());
        if (measure(rest, kSmallest) > room) {
            while (!rest.empty() && measure(rest + "...", kSmallest) > room)
                while (!rest.empty()) {  // one UTF-8 code point: continuation bytes, then the lead byte
                    const auto c = static_cast<unsigned char>(rest.back());
                    rest.pop_back();
                    if ((c & 0xC0) != 0x80) break;
                }
            while (!rest.empty() && rest.back() == ' ') rest.pop_back();
            rest += "...";
        }
        title.lines.push_back(std::move(rest));
        return title;
    }
}
