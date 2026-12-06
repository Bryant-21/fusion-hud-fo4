#pragma once
#include <optional>
#include <string>
#include <string_view>

namespace fusionhud::inspect::rename {
    // The engine's SetName strips <...> markup before renaming and never writes an empty name.
    // An unclosed '<' drops the rest of the text.
    inline std::optional<std::string> CleanName(std::string_view typed) {
        std::string name;
        bool inTag = false;
        for (const char c : typed) {
            if (c == '<') inTag = true;
            else if (c == '>' && inTag) inTag = false;
            else if (!inTag) name += c;
        }
        if (name.empty()) return std::nullopt;
        return name;
    }
}
