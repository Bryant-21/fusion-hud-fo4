#pragma once
// Who gets a key or pad button that several want: one rule for the hints providers add to the Pip-Boy, Inspect and the workbenches.
#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace fusionhud::hintkeys {
    // The virtual key of a keycap ("R", "Ctrl+F": F, "F11"), 0 for one with another name.
    inline std::uint32_t KeyOf(std::string_view keycap) {
        const auto key = keycap.substr(keycap.rfind('+') + 1);  // npos + 1: the whole text
        if (key.size() == 1 && std::isalnum(static_cast<unsigned char>(key[0]))) return static_cast<std::uint32_t>(std::toupper(static_cast<unsigned char>(key[0])));
        int number{};
        if (key.size() < 2 || key[0] != 'F' || std::from_chars(key.data() + 1, key.data() + key.size(), number).ptr != key.data() + key.size()) return 0;
        return number >= 1 && number <= 24 ? 0x6F + static_cast<std::uint32_t>(number) : 0;
    }

    inline constexpr std::string_view kScreen = "the screen itself";
    // The keycap of a hint that lost its key: the click it still answers, as Fusion UI names that button.
    inline constexpr const char* kClick = "Mouse 1";

    struct Claim {
        std::string_view mod;
        std::uint32_t code{};  // 0: none
        bool hostReads{};
    };

    // Who has each hint's code instead of it: "" where the hint keeps it. The screen's own controls win, then the first hint in
    // provider order. A hint whose provider reads its own key counts as first wherever it stands: nothing here can stop that
    // read, so one press would do both.
    inline std::vector<std::string_view> Winners(const std::vector<Claim>& hints, const std::vector<std::uint32_t>& screen) {
        std::vector<std::string_view> winners(hints.size());
        for (std::size_t i = 0; i < hints.size(); ++i) {
            if (!hints[i].hostReads || !hints[i].code) continue;
            if (std::ranges::find(screen, hints[i].code) != screen.end()) {
                winners[i] = kScreen;
                continue;
            }
            for (std::size_t other = 0; other < hints.size() && winners[i].empty(); ++other)
                if (other != i && hints[other].code == hints[i].code && winners[other].empty() && (other < i || !hints[other].hostReads)) winners[i] = hints[other].mod;
        }
        return winners;
    }
}
