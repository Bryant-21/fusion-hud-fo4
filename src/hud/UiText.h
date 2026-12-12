#pragma once
// The plugin points `textSource` at fusionframework::translations::Text at load; without it the English is used.
// `modkit mod translate-ui` collects these calls by their literal key and English, so pass literals.
#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Its own namespace: a fusionhud::Text would hide the Text draw helpers files reach through using-directives.
namespace fusionhud::i18n {
    inline std::string (*textSource)(std::string_view key, std::string_view english){};

    // The {} fields of a std::format pattern in order, or nullopt when its braces do not pair.
    inline std::optional<std::vector<std::string_view>> Fields(std::string_view pattern) {
        std::vector<std::string_view> fields;
        for (std::size_t i = 0; i < pattern.size(); ++i) {
            const bool doubled = i + 1 < pattern.size() && pattern[i + 1] == pattern[i];
            if (pattern[i] == '}') {
                if (!doubled) return std::nullopt;
                ++i;
            } else if (pattern[i] == '{') {
                if (doubled) {
                    ++i;
                    continue;
                }
                int depth = 1;
                std::size_t end = i + 1;
                for (; end < pattern.size() && depth; ++end) depth += pattern[end] == '{' ? 1 : pattern[end] == '}' ? -1 : 0;
                if (depth) return std::nullopt;
                fields.push_back(pattern.substr(i, end - i));
                i = end - 1;
            }
        }
        return fields;
    }

    // A translation is used only when its fields are the English's, in any order when all are numbered: Text feeds
    // std::vformat patterns, and one whose fields do not fit the arguments throws from inside a hook or a draw.
    inline bool FieldsFit(std::string_view translated, std::string_view english) {
        if (english.find_first_of("{}") == std::string_view::npos && translated.find_first_of("{}") == std::string_view::npos) return true;
        auto wanted = Fields(english);
        if (!wanted) return true;
        auto given = Fields(translated);
        if (!given) return false;
        const auto numbered = [](const std::vector<std::string_view>& fields) {
            return std::ranges::all_of(fields, [](std::string_view field) { return field.size() > 1 && field[1] >= '0' && field[1] <= '9'; });
        };
        if (numbered(*wanted) && numbered(*given)) {
            std::ranges::sort(*wanted);
            std::ranges::sort(*given);
        }
        return *wanted == *given;
    }

    inline std::string Text(std::string_view key, std::string_view english) {
        if (!textSource) return std::string(english);
        auto translated = textSource(key, english);
        return FieldsFit(translated, english) ? translated : std::string(english);
    }
}
