#include "core/NameCase.h"

#include <Windows.h>

namespace fusionhud::namecase {
    std::string Upper(const std::string& text) {
        const int size = static_cast<int>(text.size());
        std::wstring wide(text.size(), L'\0');
        const int length = ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), size, wide.data(), size);
        if (length <= 0) return text;
        // Invariant: the player's Windows language must not change what a name reads as (Turkish i). Simple case mapping
        // keeps the length in UTF-16.
        std::wstring upper(static_cast<std::size_t>(length), L'\0');
        if (::LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, wide.data(), length, upper.data(), length, nullptr, nullptr, 0) != length)
            return text;
        std::string out(static_cast<std::size_t>(length) * 3, '\0');
        const int bytes = ::WideCharToMultiByte(CP_UTF8, 0, upper.data(), length, out.data(), static_cast<int>(out.size()), nullptr, nullptr);
        if (bytes <= 0) return text;
        out.resize(static_cast<std::size_t>(bytes));
        return out;
    }
}
