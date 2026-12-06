#pragma once
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <istream>
#include <string>
#include <string_view>
#include <unordered_set>

namespace fusionhud::core {
    inline std::string InterfacePath(std::string_view path) {
        std::string out(path);
        std::ranges::transform(out, out.begin(), [](unsigned char c) { return c == '\\' ? '/' : static_cast<char>(std::tolower(c)); });
        if (out.starts_with("interface/")) out.erase(0, 10);
        return out;
    }

    inline std::unordered_set<std::string> Ba2InterfacePaths(std::istream& ba2) {
        char magic[4]{};
        std::uint32_t version{}, count{};
        char type[4]{};
        std::uint64_t names{};
        ba2.read(magic, 4).read(reinterpret_cast<char*>(&version), 4).read(type, 4).read(reinterpret_cast<char*>(&count), 4)
            .read(reinterpret_cast<char*>(&names), 8);
        if (!ba2 || std::string_view(magic, 4) != "BTDX") return {};
        ba2.seekg(static_cast<std::streamoff>(names));
        std::unordered_set<std::string> out;
        std::string name;
        for (std::uint32_t i = 0; i < count; ++i) {
            std::uint16_t length{};
            if (!ba2.read(reinterpret_cast<char*>(&length), 2)) return {};
            name.resize(length);
            if (!ba2.read(name.data(), length)) return {};
            out.insert(InterfacePath(name));
        }
        return out;
    }
}
