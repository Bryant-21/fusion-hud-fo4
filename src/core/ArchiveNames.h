#pragma once
// The game answers only for a file asked for by name, so addons packed in a BA2 are found by listing its name table.

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <istream>
#include <string>
#include <string_view>
#include <vector>

namespace fusionhud::archivenames {
    inline std::vector<std::string> Ba2(std::istream& in) {
        constexpr std::uint64_t kMaxTable = 64u << 20;
        char header[24];
        if (!in.read(header, sizeof(header)) || std::string_view(header, 4) != "BTDX" || std::string_view(header + 8, 4) != "GNRL") return {};
        std::uint32_t count = 0;
        std::uint64_t offset = 0;
        std::memcpy(&count, header + 12, 4);
        std::memcpy(&offset, header + 16, 8);
        in.seekg(0, std::ios::end);
        const auto end = static_cast<std::uint64_t>(in.tellg());
        if (!offset || offset >= end || end - offset > kMaxTable) return {};
        std::string table(static_cast<std::size_t>(end - offset), '\0');
        in.seekg(static_cast<std::streamoff>(offset));
        if (!in.read(table.data(), static_cast<std::streamsize>(table.size()))) return {};
        std::vector<std::string> names;
        for (std::size_t at = 0; names.size() < count && at + 2 <= table.size();) {
            const std::size_t length = static_cast<std::uint8_t>(table[at]) | static_cast<std::uint8_t>(table[at + 1]) << 8;
            if (at + 2 + length > table.size()) break;
            names.push_back(table.substr(at + 2, length));
            at += 2 + length;
        }
        return names;
    }

    inline std::string Folded(std::string_view path) {
        std::string out(path);
        for (auto& c : out) c = c == '\\' ? '/' : static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
        return out;
    }

    inline std::vector<std::string> In(const std::vector<std::string>& names, std::string_view directory) {
        auto prefix = Folded(directory);
        if (!prefix.empty() && prefix.back() != '/') prefix += '/';
        std::vector<std::string> out;
        for (const auto& name : names) {
            const auto folded = Folded(name);
            if (!folded.starts_with(prefix) || folded.find('/', prefix.size()) != std::string::npos || folded.size() == prefix.size()) continue;
            auto path = std::string(directory);
            if (!path.empty() && path.back() != '/' && path.back() != '\\') path += '/';
            out.push_back(path.append(name.substr(prefix.size())));
        }
        return out;
    }
}
