#pragma once
// path::string() throws on a character the ANSI code page cannot hold, and a range-for's directory_iterator++ throws on
// an error mid-listing; a game folder or another mod's file name can hit either.
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace fusionhud::pathtext {
    // UTF-8 holds any name: for logs, and for a file the host hands back to itself through FromUtf8.
    inline std::string Utf8(const std::filesystem::path& path) {
        try {
            const auto text = path.u8string();
            return {text.begin(), text.end()};
        } catch (const std::system_error&) {
            return "?";  // not valid UTF-16
        }
    }

    // UTF-8, else the ANSI code page: a provider's file name may be either.
    inline std::filesystem::path FromUtf8(std::string_view text) {
        try {
            return std::filesystem::path(std::u8string_view(reinterpret_cast<const char8_t*>(text.data()), text.size()));
        } catch (const std::system_error&) {
        }
        try {
            return std::filesystem::path(text);
        } catch (const std::system_error&) {
            return {};
        }
    }

    // A folder's entries, the listing ending at an error instead of throwing.
    inline std::vector<std::filesystem::directory_entry> Entries(const std::filesystem::path& folder) {
        std::vector<std::filesystem::directory_entry> entries;
        std::error_code error;
        for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) entries.push_back(*it);
        return entries;
    }
}
