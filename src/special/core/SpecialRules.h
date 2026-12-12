#pragma once
#include <algorithm>
#include <charconv>
#include <optional>
#include <string>
#include <string_view>

namespace fusionhud::special {
    inline constexpr int kRows = 8;  // List_mc: the name, then S, P, E, C, I, A, L
    inline constexpr int kMaxValue = 10;

    // ModListEntryValue's bounds: a stat never drops under 1 nor rises over 10, nor past the points left.
    inline bool CanLower(int value) { return value > 1; }
    inline bool CanRaise(int value, int pointsLeft) { return value < kMaxValue && pointsLeft > 0; }

    // SPECIALMenu loads with SM_NoBorder into a viewport inset 5% of the screen on each side: its 1280 x 720 stage scales
    // evenly to cover that and crops what spills over.
    // Where a stage point lands in the HUD's 720-tall units on a screen `width` of them wide: x + stageX * scale.
    struct Placement {
        float scale, x, y;
    };
    inline Placement NoBorder(float width) {
        const float scale = std::max(width / 1280.0F, 1.0F) * 0.9F;
        return {scale, (width - 1280.0F * scale) / 2, (720.0F - 720.0F * scale) / 2};
    }

    inline float Fill(int value) { return static_cast<float>(std::clamp(value, 0, kMaxValue)) / kMaxValue; }

    // PointCounter_tf's text ("28"); nothing before the movie fills it in.
    inline std::optional<int> Points(std::string_view text) {
        const auto first = text.find_first_not_of(" \t\r\n");
        if (first == std::string_view::npos) return std::nullopt;
        text.remove_prefix(first);
        int points{};
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), points);
        return error == std::errc{} && end != text.data() ? std::optional{points} : std::nullopt;
    }

    inline std::string Initial(std::string_view name) {
        const auto first = name.find_first_not_of(" \t\r\n");
        if (first == std::string_view::npos) return {};
        auto end = first + 1;
        while (end < name.size() && (static_cast<unsigned char>(name[end]) & 0xC0) == 0x80) ++end;
        return std::string(name.substr(first, end - first));
    }
}
