#pragma once
#include "dialogue/core/DialogueRules.h"

#include <algorithm>
#include <cctype>
#include <optional>
#include <span>
#include <string>
#include <string_view>

// Which offered option a remote request means.
namespace fusionhud::dialogue::remote {
    struct Match {
        int index = -1;
        std::string error;
    };

    inline std::string Folded(std::string_view text) {
        std::string out(text);
        std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return out;
    }

    // `number` is 1-based, in the order the options are listed. `text` matches a whole line or prompt, else a part of one line only.
    inline Match Find(std::span<const Option> options, std::optional<int> number, std::string_view text) {
        if (number.has_value() == !text.empty()) return {.error = "Give number or text, not both"};
        if (number) {
            if (*number < 1 || *number > static_cast<int>(options.size())) return {.error = "There is no option " + std::to_string(*number)};
            return {.index = *number - 1};
        }
        const auto wanted = Folded(text);
        int part = -1, parts = 0;
        for (int i = 0; i < static_cast<int>(options.size()); ++i) {
            const auto line = Folded(options[static_cast<std::size_t>(i)].text), prompt = Folded(options[static_cast<std::size_t>(i)].prompt);
            if (line == wanted || prompt == wanted) return {.index = i};
            if (line.contains(wanted) || prompt.contains(wanted)) {
                part = i;
                ++parts;
            }
        }
        if (parts == 1) return {.index = part};
        return {.error = parts ? "More than one option contains that text" : "No option contains that text"};
    }
}
