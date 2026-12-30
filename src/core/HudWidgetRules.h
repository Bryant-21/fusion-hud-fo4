#pragma once
#include "fusionframework/Config.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

// Where the player puts the widgets other mods load through HUDFramework: offsets and a factor on top of the mod's own place,
// so a widget the mod moves keeps moving. Sizes are those of the HUD movie's 1280 x 720 screen.
namespace fusionhud::hudwidgets {
    inline constexpr std::string_view kSection = "HUDFrameworkWidgets";
    inline constexpr int kMaxX = 1280, kMaxY = 720, kMinPercent = 25, kMaxPercent = 300;

    struct Look {
        int x{}, y{}, percent{100};
        bool hidden{};
        bool operator==(const Look&) const = default;
    };
    struct Place {
        double x{}, y{}, scaleX{1}, scaleY{1};
        bool visible{true};
        bool operator==(const Place&) const = default;
    };
    struct Widget {
        std::string file;
        float x{}, y{}, width{}, height{};  // as drawn now
    };

    inline Place Moved(const Place& home, const Look& look) {
        const double factor = look.percent / 100.0;
        return {home.x + look.x, home.y + look.y, home.scaleX * factor, home.scaleY * factor, home.visible && !look.hidden};
    }

    // The mod's own place. The clip still holding what was written last time was not touched since; anything else is the mod's.
    inline Place Home(const Place& now, const Place& home, const Place& written) { return now == written ? home : now; }

    // "Interface/SS2HUD.swf" -> "SS2HUD.swf", the name the mod registers it under.
    inline std::string FileOf(std::string_view url) {
        constexpr std::string_view folder = "interface/";
        const auto same = [](char a, char b) { return (a == '\\' ? '/' : a >= 'A' && a <= 'Z' ? static_cast<char>(a + 32) : a) == b; };
        if (url.size() > folder.size() && std::ranges::equal(url.substr(0, folder.size()), folder, same)) url.remove_prefix(folder.size());
        return std::string(url);
    }

    inline Look LookOf(const fusionframework::config::Document& document, const std::string& file) {
        const auto number = [&](const char* what, int low, int high, int fallback) {
            return static_cast<int>(std::clamp<std::int64_t>(document.GetInt(kSection, file + what, fallback), low, high));
        };
        return {number(" x", -kMaxX, kMaxX, 0), number(" y", -kMaxY, kMaxY, 0), number(" size", kMinPercent, kMaxPercent, 100),
                document.GetBool(kSection, file + " hidden", false)};
    }

    // Only what differs from the mod's own place is kept in the file.
    inline void SetLook(fusionframework::config::Document& document, const std::string& file, const Look& look) {
        const auto keep = [&](const char* what, auto value, auto fallback) {
            if (value == fallback) document.Remove(kSection, file + what);
            else document.Set(kSection, file + what, value);
        };
        keep(" x", look.x, 0);
        keep(" y", look.y, 0);
        keep(" size", look.percent, 100);
        keep(" hidden", look.hidden, false);
    }

    inline bool Any(const fusionframework::config::Document& document) {
        const auto* table = document.Table(kSection);
        return table && !table->as_table().empty();
    }
}
