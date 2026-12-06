#pragma once
#include "hud/UiText.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <vector>

namespace fusionhud::loading {
    // LoadingMenu's modes: Full (SetLoadingText: tip, level), Minimal (SetMinimalMode: black, logo only) and SpinnerOnly
    // (the logo over the world, no black).
    enum class Look { Full, Minimal, SpinnerOnly };

    constexpr Look LookOf(bool tipVisible, bool blackVisible) {
        return tipVisible ? Look::Full : blackVisible ? Look::Minimal : Look::SpinnerOnly;
    }

    // The black or the tip hides the screen under LoadingMenu; the spinner alone leaves it showing (a load from the title
    // starts that way, over the title menu).
    constexpr bool Covers(Look look) { return look != Look::SpinnerOnly; }

    struct Level {
        std::string label;
        int number{};       // 0: no level (title menu loads, new game)
        bool operator==(const Level&) const = default;
    };

    // LevelText_tf reads "$LEVEL" + " " + the level once translated: the trailing number, the word before it.
    inline Level ParseLevel(std::string_view text) {
        while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
        auto digits = text.size();
        while (digits > 0 && std::isdigit(static_cast<unsigned char>(text[digits - 1]))) --digits;
        if (digits == text.size() || text.size() - digits > 4) return {};
        Level level;
        for (auto at = digits; at < text.size(); ++at) level.number = level.number * 10 + (text[at] - '0');
        auto label = text.substr(0, digits);
        while (!label.empty() && std::isspace(static_cast<unsigned char>(label.back()))) label.remove_suffix(1);
        while (!label.empty() && std::isspace(static_cast<unsigned char>(label.front()))) label.remove_prefix(1);
        level.label = label.empty() ? fusionhud::i18n::Text("$LEVEL", "LEVEL") : std::string(label);
        return level;
    }

    // Pipboy_Meter sizes Fill_mc to value / max of the meter's unscaled width; a hidden fill is an empty meter.
    constexpr float MeterFill(bool fillVisible, float fillWidth, float meterWidth, float meterScaleX) {
        if (!fillVisible || meterScaleX <= 0 || meterWidth <= 0) return 0.0F;
        return std::clamp(fillWidth / (meterWidth / meterScaleX), 0.0F, 1.0F);
    }

    template <class Measure>
    std::vector<std::string> WrapLines(std::string_view text, float width, Measure&& measure) {
        std::vector<std::string> lines;
        std::string line;
        const auto push = [&](std::string word) {
            auto joined = line.empty() ? word : line + " " + word;
            if (line.empty() || measure(std::string_view(joined)) <= width) {
                line = std::move(joined);
            } else {
                lines.push_back(std::exchange(line, std::move(word)));
            }
            while (measure(std::string_view(line)) > width) {
                std::size_t cut = 0;
                for (std::size_t at = 1; at <= line.size(); ++at) {
                    if (at < line.size() && (static_cast<unsigned char>(line[at]) & 0xC0) == 0x80) continue;
                    if (measure(std::string_view(line).substr(0, at)) > width) break;
                    cut = at;
                }
                if (cut == 0) cut = 1;
                while (cut < line.size() && (static_cast<unsigned char>(line[cut]) & 0xC0) == 0x80) ++cut;
                if (cut >= line.size()) break;
                lines.push_back(line.substr(0, cut));
                line.erase(0, cut);
            }
        };
        for (std::size_t at = 0; at < text.size();) {
            auto end = text.find_first_of(" \t\r\n", at);
            if (end == std::string_view::npos) end = text.size();
            if (end > at) push(std::string(text.substr(at, end - at)));
            // A stock html field's paragraphs read back as '\r'; either break starts a new line.
            if (end < text.size() && (text[end] == '\n' || text[end] == '\r') && !line.empty()) lines.push_back(std::exchange(line, {}));
            at = end + 1;
        }
        if (!line.empty()) lines.push_back(std::move(line));
        return lines;
    }

    struct FittedTip {
        float size{};
        std::vector<std::string> lines;
    };

    // Lines of a tip at `size` are size + 5 apart, as the stock fields' leading.
    constexpr float TipPitch(float size) { return size + 5; }

    template <class Measure>
    FittedTip FitTip(std::string_view text, float width, float height, float size, float minSize, Measure&& measure) {
        FittedTip fitted;
        const auto room = [&](float at) { return std::max(1, static_cast<int>(height / TipPitch(at))); };
        for (float at = size;; at = std::max(minSize, at * 0.9F)) {
            fitted = {at, WrapLines(text, width, [&](std::string_view line) { return measure(line, at); })};
            if (static_cast<int>(fitted.lines.size()) <= room(at) || at <= minSize) break;
        }
        if (const int maxLines = room(fitted.size); static_cast<int>(fitted.lines.size()) > maxLines) {
            fitted.lines.resize(static_cast<std::size_t>(std::max(1, maxLines)));
            auto& last = fitted.lines.back();
            while (!last.empty() && measure(std::string_view(last + "..."), fitted.size) > width) {
                while (!last.empty() && (static_cast<unsigned char>(last.back()) & 0xC0) == 0x80) last.pop_back();
                if (!last.empty()) last.pop_back();
            }
            while (!last.empty() && last.back() == ' ') last.pop_back();
            last += "...";
        }
        return fitted;
    }

    // Seconds the overlay fades in over when the screen opens, and a tip over when it changes (Skyrim, FO3 / New Vegas).
    inline constexpr float kOpenFade = 0.25F, kTipFade = 0.6F;
    constexpr float FadeIn(float seconds, float over) { return over <= 0 ? 1.0F : std::clamp(seconds / over, 0.0F, 1.0F); }
}
