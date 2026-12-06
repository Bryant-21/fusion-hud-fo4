#include "hud/ColorSets.h"

#include <fusionframework/Config.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <format>
#include <optional>

namespace fusionhud::colorsets {
    namespace {
        std::optional<std::size_t> IndexOf(std::string_view name) {
            const auto found = std::ranges::find(icontint::kNames, name);
            if (found == icontint::kNames.end()) return std::nullopt;
            return static_cast<std::size_t>(found - icontint::kNames.begin());
        }

        std::optional<std::uint32_t> Hex(std::string_view text) {
            if (text.starts_with('#')) text.remove_prefix(1);
            if (text.size() != 6 || !std::ranges::all_of(text, [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; }))
                return std::nullopt;
            std::uint32_t value{};
            std::from_chars(text.data(), text.data() + text.size(), value, 16);
            return value;
        }
    }

    ColorSet Parse(std::string_view toml) {
        ColorSet set;
        std::string error;
        const auto document = fusionframework::config::Document::TryParse(toml, &error, "color set");
        if (!error.empty()) {
            set.problems.push_back("unreadable, Default used: " + error);
            return set;
        }
        const auto* colors = document.Table("Colors");
        if (!colors) {
            set.problems.emplace_back("no [Colors] table, Default used");
            return set;
        }
        std::array<bool, icontint::kCategories> given{};
        std::array<std::optional<std::size_t>, icontint::kCategories> aliasOf{};
        for (const auto& [key, value] : colors->as_table()) {
            const auto index = IndexOf(key);
            if (!index) {
                set.problems.push_back(std::format("unknown category '{}' ignored", key));
                continue;
            }
            const auto text = value.is_string() ? std::optional<std::string>(value.as_string()) : std::nullopt;
            if (const auto hex = text ? Hex(*text) : std::nullopt) {
                set.palette[*index] = *hex;
                given[*index] = true;
            } else if (const auto target = text ? IndexOf(*text) : std::nullopt) {
                aliasOf[*index] = target;
                given[*index] = true;
            } else {
                set.problems.push_back(std::format("{}: '{}' is neither RRGGBB nor a category; Default used", key, text.value_or("(not text)")));
            }
        }
        for (std::size_t i = 0; i < icontint::kCategories; ++i) {
            auto target = aliasOf[i];
            for (std::size_t hops = 0; target && aliasOf[*target] && hops < icontint::kCategories; ++hops) target = aliasOf[*target];
            if (!target) continue;
            if (aliasOf[*target]) {
                set.problems.push_back(std::format("{}: alias loop; Default used", icontint::kNames[i]));
                set.palette[i] = icontint::kDefault[i];
            } else {
                set.palette[i] = set.palette[*target];
            }
        }
        for (std::size_t i = 0; i < icontint::kCategories; ++i)
            if (!given[i]) set.problems.push_back(std::format("{} missing; Default used", icontint::kNames[i]));
        return set;
    }
}
