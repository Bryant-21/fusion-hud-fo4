#pragma once
// The plugin points `textSource` at fusionframework::translations::Text at load; without it the English is used.
// `modkit mod translate-ui` collects these calls by their literal key and English, so pass literals.
#include <string>
#include <string_view>

// Its own namespace: a fusionhud::Text would hide the Text draw helpers files reach through using-directives.
namespace fusionhud::i18n {
    inline std::string (*textSource)(std::string_view key, std::string_view english){};

    inline std::string Text(std::string_view key, std::string_view english) {
        return textSource ? textSource(key, english) : std::string(english);
    }
}
