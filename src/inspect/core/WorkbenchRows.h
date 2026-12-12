#pragma once
// Split as FallUI does: a sorting mod's "[Tag] Name | part | part" becomes the name and a subtitle; the tag goes (the
// row's icon stands in for it).
#include <string>
#include <string_view>

namespace fusionhud::inspect::workbench {
    struct RowText {
        std::string name, subtitle;
    };

    inline std::string_view Trim(std::string_view text) {
        const auto first = text.find_first_not_of(" \t");
        if (first == std::string_view::npos) return {};
        return text.substr(first, text.find_last_not_of(" \t") - first + 1);
    }

    inline RowText SplitName(std::string_view text) {
        auto rest = Trim(text);
        if (const auto close = rest.find(']'); rest.starts_with('[') && close != std::string_view::npos && !Trim(rest.substr(close + 1)).empty())
            rest = Trim(rest.substr(close + 1));
        auto bar = rest.find('|');
        RowText row{.name = std::string(Trim(rest.substr(0, bar)))};
        while (bar != std::string_view::npos) {
            rest = rest.substr(bar + 1);
            bar = rest.find('|');
            const auto part = Trim(rest.substr(0, bar));
            if (part.empty()) continue;
            if (!row.subtitle.empty()) row.subtitle += " | ";
            row.subtitle += part;
        }
        if (row.name.empty()) row = {.name = std::string(Trim(text))};
        return row;
    }

    inline std::string JoinSubtitle(std::string_view subtitle, std::string_view description) {
        std::string line;
        for (auto c : description) {
            if (c == '\n' || c == '\r' || c == '\t') c = ' ';
            if (c != ' ' || (!line.empty() && line.back() != ' ')) line += c;
        }
        while (!line.empty() && line.back() == ' ') line.pop_back();
        if (line.empty()) return std::string(subtitle);
        return subtitle.empty() ? line : std::string(subtitle) + " \xC2\xB7 " + line;
    }
}
